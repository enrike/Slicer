/*
    ixi audio — a picture of the user's behind the field (guide §3, SETTINGS, "Background image"; from SpinDrum).
    SPDX-License-Identifier: GPL-3.0-or-later

    Sessions link the picture (path and name; SessionStore::resolveFile finds it). load() reads a PNG or JPG file, turns it the
    way its camera says (EXIF) and makes it no larger than a screen needs. unpack() reads the copy that sessions saved before
    25 Dec 2026 carry (a data URL). Both take a while: run them off the message and audio threads. draw() paints it over
    the background colour; it scales the picture itself (some 20 to 80 ms), but only when the picture, the size
    or the fit change: `Scaled` keeps the result, so that Amount and the guides move smoothly. Paint into a cached layer all the same.
*/
#pragma once

#include <JuceHeader.h>
#include <vector>

namespace ixi
{
struct BackImage
{
    static constexpr int kMaxSide = 3840;   // px in memory, the longest side: a 4K screen, and an A4 score at 300 dpi whole (59 MB at most)
    static constexpr float kDefaultAmount = 0.35f;
    static constexpr const char* kExtensions = "png;jpg;jpeg";
    static constexpr const char* kPatterns = "*.png;*.jpg;*.jpeg;*.PNG;*.JPG;*.JPEG";   // upper case too: README §10

    struct Picture
    {
        juce::Image image;
        float brightness = 1.0f, cover = 1.0f;   // average brightness and opacity: for the ink of what goes on top
        bool ok() const { return image.isValid(); }
    };

    static Picture load (const juce::File& file)
    {
        juce::MemoryBlock bytes;
        if (file.getSize() > 100 * 1024 * 1024 || ! file.loadFileAsData (bytes)) return {};
        return measure (decode (bytes));
    }

    /** `data`: "data:image/...;base64,...", from a session with the copy inside. Keep the text: saving again writes it as it was. */
    static Picture unpack (const juce::String& data)
    {
        const int comma = data.indexOfChar (',');
        if (data.length() > 5000000 || ! data.startsWith ("data:image/") || comma < 0) return {};
        juce::MemoryOutputStream bytes;
        if (! juce::Base64::convertFromBase64 (bytes, data.substring (comma + 1))) return {};
        return measure (decode (bytes.getMemoryBlock()));
    }

    /** The picture already scaled, kept between calls of draw(). One per field, in the component that paints it. */
    struct Scaled { juce::Image from, fitted; juce::Rectangle<float> area; int w = 0, h = 0; bool crop = false; };

    /** Stretch: each item stays on the same point of the image at any window size. Crop: fills it, keeping the proportions. */
    static void draw (juce::Graphics& g, juce::Rectangle<float> area, const juce::Image& image, float amount, bool crop, Scaled& kept)
    {
        if (! image.isValid() || amount <= 0 || area.isEmpty()) return;
        const auto scale = (double) g.getInternalContext().getPhysicalPixelScaleFactor();
        const int w = juce::jmax (1, juce::roundToInt (area.getWidth() * scale)), h = juce::jmax (1, juce::roundToInt (area.getHeight() * scale));
        if (kept.from != image || kept.area != area || kept.w != w || kept.h != h || kept.crop != crop)
        {
            auto part = image.getBounds().toDouble();   // what is seen of the image, in its own pixels
            if (crop)
            {
                const double k = juce::jmin (part.getWidth() / area.getWidth(), part.getHeight() / area.getHeight());
                part = part.withSizeKeepingCentre (area.getWidth() * k, area.getHeight() * k);
            }
            kept = { image, resample (image, part, w, h), area, w, h, crop };
        }
        const juce::Graphics::ScopedSaveState state (g);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.setOpacity (juce::jmin (1.0f, amount));
        g.drawImage (kept.fitted, area, juce::RectanglePlacement (juce::RectanglePlacement::stretchToFit));
    }

    /** An area of an image scaled to w x h (from Slicer). Each pixel is the average of all that it covers: JUCE's own filter looks
        only at the nearest pixels, and when reducing, some lines of a score nearly disappear and others come out black. */
    static juce::Image resample (const juce::Image& source, juce::Rectangle<double> area, int w, int h)
    {
        if (! source.isValid() || w < 1 || h < 1) return {};
        if (area == source.getBounds().toDouble() && w == source.getWidth() && h == source.getHeight()) return source;
        const auto across = makeTaps (area.getX(), area.getWidth(), source.getWidth(), w), down = makeTaps (area.getY(), area.getHeight(), source.getHeight(), h);
        juce::Image out (source.getFormat(), w, h, false, juce::SoftwareImageType());
        const juce::Image::BitmapData s (source, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData d (out, juce::Image::BitmapData::writeOnly);
        const int ch = source.isARGB() ? 4 : source.isRGB() ? 3 : 1;

        // one output row at a time; the source rows already scaled across are kept while they are needed
        const size_t rowSize = (size_t) (w * ch);
        size_t most = 1;
        for (auto& t : down) most = juce::jmax (most, t.weights.size());
        std::vector<std::vector<float>> rows (most + 1, std::vector<float> (rowSize));
        std::vector<int> rowOf (most + 1, -1);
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
                        const auto* px = line + u.first * s.pixelStride;
                        float c[4] {};
                        for (const float v : u.weights) { for (int q = 0; q < ch; ++q) c[q] += v * (float) px[q]; px += s.pixelStride; }
                        for (int q = 0; q < ch; ++q) row[(size_t) (x * ch + q)] = c[q];
                    }
                }
                const float v = t.weights[k];
                for (size_t q = 0; q < rowSize; ++q) acc[q] += v * row[q];
            }
            auto* o = d.getLinePointer (y);
            for (int x = 0; x < w; ++x, o += d.pixelStride)
                for (int q = 0; q < ch; ++q) o[q] = (juce::uint8) juce::jlimit (0, 255, (int) (acc[(size_t) (x * ch + q)] + 0.5f));
        }
        return out;
    }

private:
    /** Weights of the source pixels that make each output pixel (triangle filter, wider when reducing). */
    struct Taps { int first = 0; std::vector<float> weights; };
    static std::vector<Taps> makeTaps (double start, double length, int limit, int n)
    {
        std::vector<Taps> all ((size_t) n);
        const double step = length / n, support = juce::jmax (1.0, step);
        for (int i = 0; i < n; ++i)
        {
            const double centre = start + (i + 0.5) * step - 0.5;
            const int a = juce::jlimit (0, limit - 1, (int) std::ceil (centre - support)), b = juce::jlimit (a, limit - 1, (int) std::floor (centre + support));
            auto& t = all[(size_t) i];
            t.first = a;
            double sum = 0;
            for (int k = a; k <= b; ++k)
            {
                const double v = juce::jmax (0.0, 1.0 - std::abs (k - centre) / support);
                t.weights.push_back ((float) v);
                sum += v;
            }
            if (sum <= 0) { t.weights.assign (1, 1.0f); sum = 1; }
            for (auto& v : t.weights) v = (float) (v / sum);
        }
        return all;
    }

    struct Header { int w = 0, h = 0, orientation = 1; };

    /** Size and orientation, before decoding: a small damaged file can claim a picture that does not fit in memory. */
    static Header readHeader (const juce::uint8* d, size_t n)
    {
        Header r;
        auto be16 = [d] (size_t i) { return (int) ((d[i] << 8) | d[i + 1]); };
        static const juce::uint8 png[] = { 0x89, 'P', 'N', 'G' };
        if (n > 24 && std::equal (png, png + 4, d))
        {
            r.w = be16 (16) > 0 ? 0 : be16 (18);   // over 65535: refused
            r.h = be16 (20) > 0 ? 0 : be16 (22);
            return r;
        }
        if (n < 4 || d[0] != 0xff || d[1] != 0xd8) return r;
        for (size_t i = 2; i + 9 < n;)
        {
            if (d[i] != 0xff) return r;
            const int marker = d[i + 1];
            if (marker == 0xff) { ++i; continue; }
            const size_t len = (size_t) be16 (i + 2);
            if (len < 2) return r;
            if (marker == 0xe1) r.orientation = exifOrientation (d + i + 4, juce::jmin (len - 2, n - i - 4));
            if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc)
            {
                r.h = be16 (i + 5);
                r.w = be16 (i + 7);
                return r;
            }
            i += 2 + len;
        }
        return r;
    }

    static int exifOrientation (const juce::uint8* d, size_t n)
    {
        if (n < 14 || std::memcmp (d, "Exif\0\0", 6) != 0) return 1;
        d += 6; n -= 6;
        const bool little = d[0] == 'I';
        auto u16 = [&] (size_t i) { return (size_t) (little ? d[i] | (d[i + 1] << 8) : (d[i] << 8) | d[i + 1]); };
        auto u32 = [&] (size_t i) { return little ? u16 (i) | (u16 (i + 2) << 16) : (u16 (i) << 16) | u16 (i + 2); };
        const size_t ifd = u32 (4);
        if (ifd > n || n - ifd < 2) return 1;
        const size_t count = u16 (ifd);
        for (size_t k = 0, at = ifd + 2; k < count && at + 12 <= n; ++k, at += 12)
            if (u16 (at) == 0x0112) { const int o = (int) u16 (at + 8); return o >= 1 && o <= 8 ? o : 1; }
        return 1;
    }

    static juce::Image decode (const juce::MemoryBlock& bytes)
    {
        const auto h = readHeader (static_cast<const juce::uint8*> (bytes.getData()), bytes.getSize());
        if (h.w < 1 || h.h < 1 || (juce::int64) h.w * h.h > 100 * 1000 * 1000) return {};
        try
        {
            auto image = juce::ImageFileFormat::loadFrom (bytes.getData(), bytes.getSize());
            if (! image.isValid()) return {};
            // plain memory: safe to use away from the message thread on every platform
            image = juce::SoftwareImageType().convert (image);
            return upright (shrink (image, kMaxSide), h.orientation);
        }
        catch (const std::bad_alloc&) { return {}; }
    }

    static juce::Image shrink (const juce::Image& image, int side)
    {
        const double k = side / (double) juce::jmax (image.getWidth(), image.getHeight());
        if (k >= 1) return image;
        return resample (image, image.getBounds().toDouble(), juce::jmax (1, juce::roundToInt (image.getWidth() * k)), juce::jmax (1, juce::roundToInt (image.getHeight() * k)));
    }

    /** JUCE ignores the EXIF orientation: without this the photos of a phone would lie on their side. */
    static juce::Image upright (const juce::Image& src, int o)
    {
        if (o <= 1) return src;
        const int W = src.getWidth(), H = src.getHeight(), w = o >= 5 ? H : W, h = o >= 5 ? W : H;
        juce::Image out (src.getFormat(), w, h, true, juce::SoftwareImageType());
        const juce::Image::BitmapData from (src, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData to (out, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const int a = o >= 5 ? y : x, b = o >= 5 ? x : y;
                const int sx = (o == 2 || o == 3 || o == 7 || o == 8) ? W - 1 - a : a;
                const int sy = (o == 3 || o == 4 || o == 6 || o == 7) ? H - 1 - b : b;
                std::memcpy (to.getPixelPointer (x, y), from.getPixelPointer (sx, sy), (size_t) from.pixelStride);
            }
        return out;
    }

    static Picture measure (const juce::Image& image)
    {
        if (! image.isValid()) return {};
        Picture p;
        p.image = image;
        double light = 0, alpha = 0;
        int count = 0;
        const juce::Image::BitmapData px (image, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < px.height; y += 8)
            for (int x = 0; x < px.width; x += 8)
            {
                const auto c = px.getPixelColour (x, y);
                light += c.getPerceivedBrightness() * c.getFloatAlpha();
                alpha += c.getFloatAlpha();
                ++count;
            }
        if (alpha > 0) p.brightness = (float) (light / alpha);
        p.cover = (float) (alpha / juce::jmax (1, count));
        return p;
    }
};
} // namespace ixi
