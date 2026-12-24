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

#include <JuceHeader.h>
#include <memory>

namespace slicer
{
/** A picture of the user's behind the field (ixi-juce-guide §3 "Background image"). The sessions link its file, like the
    samples. Never changed once made, so it can be shared between threads. */
struct FieldImage
{
    juce::String name, path;                             // path: empty only for a copy (below)
    juce::String id;                                     // changes with the file or its contents
    juce::String data;                                   // only sessions of the first builds: a copy inside the session (data URL)
    juce::Image image;                                   // ARGB; not valid: a link whose file is not there, or not read yet

    static constexpr int kMaxSide = 3840;                // kept in memory no larger than a 4K screen needs
    static constexpr float kDefaultAmount = 0.35f;

    /** Reads a PNG or JPG, turned as its EXIF says. Slow: not on the message thread. nullptr when it cannot be read. */
    static std::shared_ptr<const FieldImage> fromFile (const juce::File&);
    /** Only the link, without the picture. */
    static std::shared_ptr<const FieldImage> link (const juce::String& name, const juce::String& path);
    /** The copy inside an old session. nullptr when the data is not a PNG or JPEG data URL, or is broken. */
    static std::shared_ptr<const FieldImage> fromData (const juce::String& name, const juce::String& data);
    static bool isImageFile (const juce::File& f)        { return f.hasFileExtension ("png;jpg;jpeg"); }
    /** The id of a file as it is now (path and date). */
    static juce::String idOf (const juce::File&);
};

/** The area of an image scaled to w x h (ARGB). Filters over the whole area of each pixel, so that thin lines (a stave)
    survive a large reduction. */
juce::Image resample (const juce::Image& source, juce::Rectangle<double> area, int w, int h);
} // namespace slicer
