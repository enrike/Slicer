/*
    ixi audio — the Session rows of the side panel (from Slicer). SPDX-License-Identifier: GPL-3.0-or-later

        row 1:  Session [combo..............][x][Save][Import]
        row 2:  [new session]

    Sizes: x 22, Save 40, Import 50 (6 px gaps), row 22 px high; row 2 is 20 px, 4 px below:
    "new session" 84 wide on the left. Fonts 10 px (x 12). "reset to default" is the last row of the SETTINGS card (guide §3).
    Combo texts: "No sessions" when empty, "None selected" when nothing is selected.
    "new session" is a ConfirmButton ("Sure?" for 3 s); x has no confirmation
    (the file is kept) and is enabled whenever a session is selected.

    Needs: look/IxiUiKit.h (StyledButton, ConfirmButton, TextItem) and ui/ReselectComboBox.h
    (a ComboBox with `onReselect`, fired when the selected item is picked again).
*/
#pragma once

#include "../look/IxiUiKit.h"
#include "../ui/ReselectComboBox.h"

namespace ixi
{
class SessionRow : public juce::Component
{
public:
    // What the app does (normally through SessionStore); all optional.
    std::function<void (int index)> onSelect;     // also called when the current one is picked again
    std::function<void (int index)> onRemove;
    std::function<void()> onSave, onImport, onNew;

    explicit SessionRow (const juce::String& appName)
    {
        using namespace ui;
        label.setText ("Session");
        for (auto* c : std::initializer_list<juce::Component*> { &label, &combo, &removeBtn, &saveBtn, &importBtn, &newBtn })
            addAndMakeVisible (c);

        combo.setTextWhenNoChoicesAvailable ("No sessions");
        combo.setTextWhenNothingSelected ("No sessions");
        combo.onChange = [this]
        {
            removeBtn.setEnabled (combo.getSelectedItemIndex() >= 0);
            if (! updating && onSelect && combo.getSelectedItemIndex() >= 0) onSelect (combo.getSelectedItemIndex());
        };
        combo.onReselect = combo.onChange;   // picking the current session again reloads it

        removeBtn.setTooltip ("Remove the selected session from the list (its file is not deleted)");
        removeBtn.onClick = [this] { if (onRemove && combo.getSelectedItemIndex() >= 0) onRemove (combo.getSelectedItemIndex()); };
        removeBtn.setEnabled (false);
        saveBtn.setTooltip ("Save the session (settings and loaded samples) to a JSON file");
        saveBtn.onClick = [this] { if (onSave) onSave(); };
        importBtn.setTooltip ("Import " + appName + " JSON session(s): select one or several files");
        importBtn.onClick = [this] { if (onImport) onImport(); };
        newBtn.setTooltip ("Start from scratch with the default settings");
        newBtn.onConfirm = [this] { if (onNew) onNew(); };
    }

    /** What "new session" does in this app, above all whether the samples stay. */
    void setNewSessionTooltip (const juce::String& text) { newBtn.setTooltip (text); }

    /** Refills the combo (no notification). selectedIndex -1 = none. */
    void setSessions (const juce::StringArray& names, int selectedIndex)
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        combo.clear (juce::dontSendNotification);
        for (int i = 0; i < names.size(); ++i) combo.addItem (names[i], i + 1);
        combo.setTextWhenNothingSelected (names.isEmpty() ? "No sessions" : "None selected");
        if (selectedIndex >= 0) combo.setSelectedItemIndex (selectedIndex, juce::dontSendNotification);
        removeBtn.setEnabled (selectedIndex >= 0);
    }

    static constexpr int idealHeight = 22 + 4 + 20;

    void resized() override
    {
        auto row = getLocalBounds().removeFromTop (22);
        auto rightAlign = [&row] (juce::Component& c, int w, int gap = 6)
        {
            c.setBounds (row.removeFromRight (w));
            row.removeFromRight (gap);
        };
        label.setBounds (row.removeFromLeft (label.getIdealWidth()));
        row.removeFromLeft (6);
        rightAlign (importBtn, 50);
        rightAlign (saveBtn, 40);
        rightAlign (removeBtn, 22);
        combo.setBounds (row);

        auto row2 = getLocalBounds().withTrimmedTop (22 + 4).removeFromTop (20);
        newBtn.setBounds (row2.removeFromLeft (84));
    }

    ReselectComboBox combo;

private:
    ui::TextItem label { ui::sans (11.0f), ui::slate700 };
    ui::StyledButton removeBtn { ui::u8 (IXI_TIMES), ui::StyledButton::danger(), 12.0f },
                     saveBtn { "Save", ui::StyledButton::dark(), 10.0f },
                     importBtn { "Import", ui::StyledButton::normal(), 10.0f };
    ui::ConfirmButton newBtn { "new session", ui::StyledButton::normal(), 10.0f };
    bool updating = false;
};
} // namespace ixi
