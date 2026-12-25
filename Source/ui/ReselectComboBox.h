// ixi template (from Lauki) — ComboBox that also reports choosing the item that is already selected
// (JUCE's ComboBox stays silent then, so a session could not be reloaded after changing things).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace ixi
{

class ReselectComboBox : public juce::ComboBox
{
public:
    std::function<void()> onReselect;

    // Same as juce::ComboBox::showPopup(), but the result goes through itemChosen()
    void showPopup() override
    {
        if (! isEnabled()) return;
        auto menu = *getRootMenu();
        if (menu.getNumItems() > 0)
        {
            const int selected = getSelectedId();
            for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
            {
                auto& item = it.getItem();
                if (item.itemID != 0) item.isTicked = item.itemID == selected;
            }
        }
        else
        {
            menu.addItem (1, getTextWhenNoChoicesAvailable(), false, false);
        }
        juce::Label* ownLabel = nullptr;   // the ComboBox's own label is private: find it among the children
        for (auto* c : getChildren())
            if (auto* l = dynamic_cast<juce::Label*> (c)) { ownLabel = l; break; }
        auto& lf = getLookAndFeel();
        menu.setLookAndFeel (&lf);
        auto options = ownLabel != nullptr ? lf.getOptionsForComboBoxPopupMenu (*this, *ownLabel)
                                        : juce::PopupMenu::Options().withTargetComponent (this);
        menu.showMenuAsync (options, [safe = juce::Component::SafePointer<ReselectComboBox> (this)] (int result)
        {
            if (safe != nullptr) safe->itemChosen (result);
        });
    }

    // Separate from the menu so it can be tested
    void itemChosen (int result)
    {
        hidePopup();
        if (result == 0 || getNumItems() == 0) return;
        if (result == getSelectedId()) { if (onReselect) onReselect(); }
        else setSelectedId (result, juce::sendNotificationSync);
    }
};

} // namespace ixi
