/*
    Slicer - 8-layer sample slicer with a 2D control field
    Copyright (C) 2026 ixi audio (www.ixi-audio.net)

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "FieldImage.h"
#include <vector>

namespace slicer
{
namespace
{
constexpr double kMaxPixels = 120.0e6;                   // larger ones are refused before decoding (memory)
constexpr juce::int64 kMaxFileBytes = 200 * 1024 * 1024;

struct Info { int w = 0, h = 0, orientation = 1; };

/** Size and EXIF orientation from the headers, without decoding. w = 0: not a PNG or JPEG. */
Info readInfo (const juce::uint8* d, size_t size)
{
    Info info;
    auto be16 = [d] (size_t i) { return (int) juce::ByteOrder::bigEndianShort (d + i); };
    if (size > 24 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G')
    {
        info.w = (int) juce::ByteOrder::bigEndianInt (d + 16);
        info.h = (int) juce::ByteOrder::bigEndianInt (d + 20);
        return info;
    }
    if (size < 4 || d[0] != 0xff || d[1] != 0xd8) return info;
    for (size_t i = 2; i + 9 < size;)
    {
        if (d[i] != 0xff) break;
        const int marker = d[i + 1];
        if (marker == 0xff) { ++i; continue; }           // padding
        const size_t len = (size_t) be16 (i + 2), body = i + 4;
        if (len < 2) break;
        if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc)
        {
            info.h = be16 (body + 1);
            info.w = be16 (body + 3);
            return info;
        }
        if (marker == 0xe1 && len >= 22 && body + len - 2 <= size && std::memcmp (d + body, "Exif\0\0", 6) == 0)
        {
            const auto* t = d + body + 6;                // TIFF header
            const size_t n = len - 8;
            const bool little = t[0] == 'I';
            auto u16 = [&] (size_t k) { return (size_t) (little ? juce::ByteOrder::littleEndianShort (t + k) : juce::ByteOrder::bigEndianShort (t + k)); };
            auto u32 = [&] (size_t k) { return (size_t) (little ? juce::ByteOrder::littleEndianInt (t + k) : juce::ByteOrder::bigEndianInt (t + k)); };
            const size_t ifd = u32 (4);
            if (ifd < n && n - ifd >= 2)
            {
                const size_t count = u16 (ifd);
                for (size_t k = 0; k < count && ifd + 2 + (k + 1) * 12 <= n; ++k)
                    if (const size_t e = ifd + 2 + k * 12; u16 (e) == 0x0112)
                        if (const auto o = u16 (e + 8); o >= 1 && o <= 8) info.orientation = (int) o;
            }
        }
        i = body + len - 2;
    }
    return info;
}

juce::Image decode (const void* bytes, size_t size, int& orientation)
{
    const auto info = readInfo (static_cast<const juce::uint8*> (bytes), size);
    orientation = info.orientation;
    if (info.w <= 0 || info.h <= 0 || (double) info.w * (double) info.h > kMaxPixels) return {};
    return juce::ImageFileFormat::loadFrom (bytes, size);
}

/** Turns or mirrors the image as its EXIF orientation (1-8) asks. */
juce::Image oriented (const juce::Image& in, int o)
{
    if (o <= 1) return in;
    const int w = in.getWidth(), h = in.getHeight();
    const bool swap = o >= 5;
    juce::Image out (juce::Image::ARGB, swap ? h : w, swap ? w : h, true, juce::SoftwareImageType());
    const juce::Image::BitmapData s (in, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData d (out, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < d.height; ++y)
        for (int x = 0; x < d.width; ++x)
        {
            int sx = swap ? y : x, sy = swap ? x : y;
            if (o == 2 || o == 3 || o == 7 || o == 8) sx = w - 1 - sx;
            if (o == 3 || o == 4 || o == 6 || o == 7) sy = h - 1 - sy;
            std::memcpy (d.getPixelPointer (x, y), s.getPixelPointer (sx, sy), 4);
        }
    return out;
}

bool isTransparent (const juce::Image& im)
{
    const juce::Image::BitmapData b (im, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < b.height; ++y)
        for (int x = 0; x < b.width; ++x)
            if (reinterpret_cast<const juce::PixelARGB*> (b.getPixelPointer (x, y))->getAlpha() < 250) return true;
    return false;
}

/** Weights of the source pixels that make each output pixel (triangle filter, wider when reducing). */
struct Taps { int first = 0; std::vector<float> weights; };
std::vector<Taps> makeTaps (double start, double length, int limit, int n)
{
    std::vector<Taps> all ((size_t) n);
    const double step = length / n, support = std::max (1.0, step);
    for (int i = 0; i < n; ++i)
    {
        const double centre = start + (i + 0.5) * step - 0.5;
        const int a = juce::jlimit (0, limit - 1, (int) std::ceil (centre - support)), b = juce::jlimit (a, limit - 1, (int) std::floor (centre + support));
        auto& t = all[(size_t) i];
        t.first = a;
        double sum = 0;
        for (int k = a; k <= b; ++k)
        {
            const double v = std::max (0.0, 1.0 - std::abs (k - centre) / support);
            t.weights.push_back ((float) v);
            sum += v;
        }
        if (sum <= 0) { t.weights.assign (1, 1.0f); sum = 1; }
        for (auto& v : t.weights) v = (float) (v / sum);
    }
    return all;
}
} // namespace

juce::Image resample (const juce::Image& source, juce::Rectangle<double> area, int w, int h)
{
    if (! source.isValid() || w < 1 || h < 1) return {};
    const auto in = source.convertedToFormat (juce::Image::ARGB);
    const auto across = makeTaps (area.getX(), area.getWidth(), in.getWidth(), w), down = makeTaps (area.getY(), area.getHeight(), in.getHeight(), h);
    juce::Image out (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
    const juce::Image::BitmapData s (in, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData d (out, juce::Image::BitmapData::writeOnly);

    // one output row at a time; the source rows already scaled across are kept while they are needed
    const size_t rowSize = (size_t) w * 4;
    std::vector<std::vector<float>> rows;
    std::vector<int> rowOf;
    size_t most = 1;
    for (auto& t : down) most = std::max (most, t.weights.size());
    rows.assign (most + 1, std::vector<float> (rowSize));
    rowOf.assign (most + 1, -1);
    std::vector<float> acc (rowSize);
    for (int y = 0; y < h; ++y)
    {
        const auto& t = down[(size_t) y];
        std::fill (acc.begin(), acc.end(), 0.0f);
        for (size_t k = 0; k < t.weights.size(); ++k)
        {
            const int sy = t.first + (int) k;
            const size_t slot = (size_t) sy % rows.size();
            auto& row = rows[slot];
            if (rowOf[slot] != sy)
            {
                rowOf[slot] = sy;
                const auto* line = s.getLinePointer (sy);
                for (int x = 0; x < w; ++x)
                {
                    const auto& u = across[(size_t) x];
                    float c[4] {};
                    const auto* p = line + u.first * s.pixelStride;
                    for (const float v : u.weights) { for (int q = 0; q < 4; ++q) c[q] += v * p[q]; p += s.pixelStride; }
                    for (int q = 0; q < 4; ++q) row[(size_t) (x * 4 + q)] = c[q];
                }
            }
            const float v = t.weights[k];
            for (size_t q = 0; q < rowSize; ++q) acc[q] += v * row[q];
        }
        auto* o = d.getLinePointer (y);
        for (int x = 0; x < w; ++x, o += d.pixelStride)
            for (int q = 0; q < 4; ++q) o[q] = (juce::uint8) juce::jlimit (0, 255, (int) (acc[(size_t) (x * 4 + q)] + 0.5f));
    }
    return out;
}

juce::String FieldImage::idOf (const juce::String& data)
{
    // FNV-1a, written as in Circles
    juce::uint32 hash = 2166136261u;
    for (auto* p = data.toRawUTF8(); *p != 0; ++p) hash = (hash ^ (juce::uint8) *p) * 16777619u;
    juce::String s;
    do { s = juce::String::charToString ((juce::juce_wchar) "0123456789abcdefghijklmnopqrstuvwxyz"[hash % 36]) + s; hash /= 36; } while (hash != 0);
    return s + "-" + juce::String (data.getNumBytesAsUTF8());
}

std::shared_ptr<const FieldImage> FieldImage::fromData (const juce::String& name, const juce::String& data)
{
    const bool png = data.startsWithIgnoreCase ("data:image/png;base64,"), jpeg = data.startsWithIgnoreCase ("data:image/jpeg;base64,");
    if (! (png || jpeg) || data.getNumBytesAsUTF8() > 8000000) return nullptr;
    juce::MemoryOutputStream bytes;
    if (! juce::Base64::convertFromBase64 (bytes, data.fromFirstOccurrenceOf (",", false, false))) return nullptr;
    int orientation = 1;
    const auto decoded = decode (bytes.getData(), bytes.getDataSize(), orientation);
    if (! decoded.isValid()) return nullptr;
    auto r = std::make_shared<FieldImage>();
    r->name = name.isNotEmpty() ? name : juce::String ("image");
    r->data = data;
    r->id = idOf (data);
    r->image = oriented (decoded.convertedToFormat (juce::Image::ARGB), orientation);
    return r;
}

std::shared_ptr<const FieldImage> FieldImage::fromFile (const juce::File& file)
{
    juce::MemoryBlock bytes;
    if (file.getSize() > kMaxFileBytes || ! file.loadFileAsData (bytes)) return nullptr;
    int orientation = 1;
    auto full = decode (bytes.getData(), bytes.getSize(), orientation);
    if (! full.isValid()) return nullptr;
    bytes.reset();

    auto scaled = [] (int side, double by) { return std::max (1, juce::roundToInt (side * by)); };
    const double k0 = std::min (1.0, (double) kMaxSide / std::max (full.getWidth(), full.getHeight()));
    full = resample (full, full.getBounds().toDouble(), scaled (full.getWidth(), k0), scaled (full.getHeight(), k0));
    full = oriented (full, orientation);
    double k = 1.0;
    juce::String data;
    for (int turn = 0; turn < 8; ++turn, k *= 0.75)
    {
        const auto small = turn == 0 ? full : resample (full, full.getBounds().toDouble(), scaled (full.getWidth(), k), scaled (full.getHeight(), k));
        juce::MemoryOutputStream out;
        const bool holes = isTransparent (small);
        if (holes) juce::PNGImageFormat().writeImageToStream (small, out);
        else
        {
            juce::JPEGImageFormat jpeg;
            jpeg.setQuality (0.82f);
            jpeg.writeImageToStream (small.convertedToFormat (juce::Image::RGB), out);
        }
        data = (holes ? "data:image/png;base64," : "data:image/jpeg;base64,") + juce::Base64::toBase64 (out.getData(), out.getDataSize());
        if ((int) data.getNumBytesAsUTF8() <= kMaxChars) break;
    }
    return fromData (file.getFileName(), data);
}
} // namespace slicer
