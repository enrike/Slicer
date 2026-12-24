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

/** Linux: asks the window manager to make an X11 window full screen, or to put it back (_NET_WM_STATE_FULLSCREEN).
    JUCE's kiosk mode only gives the window the size of the display, and desktop panels may stay on top of it.
    False if there is no X server. Its own file because the X11 headers clash with JUCE's names. */
bool x11RequestFullScreen (unsigned long window, bool shouldBeFullScreen);
