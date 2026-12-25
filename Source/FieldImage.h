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

#pragma once

#include "look/BackImage.h"
#include <memory>

namespace slicer
{
/** The user's picture behind the field (ixi-juce-guide §3 "Background image") and where it comes from. The sessions link its
    file, like the samples. Reading and drawing: ixi::BackImage. Never changed once made, so it can be shared between threads. */
struct FieldImage
{
    juce::String name, path;                             // path: empty only for a copy (below)
    juce::String id;                                     // changes with the file or its contents
    juce::String data;                                   // only sessions of the first builds: a copy inside the session (data URL)
    juce::Image image;                                   // not valid: a link whose file is not there, or not read yet

    /** Reads a PNG or JPG. Slow: not on the message thread. nullptr when it cannot be read. */
    static std::shared_ptr<const FieldImage> fromFile (const juce::File& file)
    {
        const auto id = idOf (file);                     // before reading: if it changes meanwhile, it is read again next time
        return make (file.getFileName(), file.getFullPathName(), id, {}, ixi::BackImage::load (file).image);
    }
    /** Only the link, without the picture. */
    static std::shared_ptr<const FieldImage> link (const juce::String& name, const juce::String& path)
    {
        auto r = std::make_shared<FieldImage>();
        r->name = name;
        r->path = path;
        r->id = "link|" + path;
        return r;
    }
    /** The copy inside an old session. nullptr when it is broken. */
    static std::shared_ptr<const FieldImage> fromData (const juce::String& name, const juce::String& data)
    {
        return make (name.isNotEmpty() ? name : juce::String ("image"), {}, "copy|" + juce::String::toHexString (data.hashCode64()), data,
                     ixi::BackImage::unpack (data).image);
    }
    static bool isImageFile (const juce::File& f)        { return f.hasFileExtension (ixi::BackImage::kExtensions); }
    /** The id of a file as it is now (path and date). */
    static juce::String idOf (const juce::File& f)       { return f.getFullPathName() + "|" + juce::String (f.getLastModificationTime().toMilliseconds()); }

private:
    static std::shared_ptr<const FieldImage> make (const juce::String& name, const juce::String& path, const juce::String& id,
                                                   const juce::String& data, const juce::Image& image)
    {
        if (! image.isValid()) return nullptr;
        auto r = std::make_shared<FieldImage>();
        r->name = name;
        r->path = path;
        r->id = id;
        r->data = data;
        r->image = image;
        return r;
    }
};
} // namespace slicer
