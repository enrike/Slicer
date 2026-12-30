/*
    ixi audio — sessions shared by the JUCE apps (from Slicer). SPDX-License-Identifier: GPL-3.0-or-later

    A session is a JSON object written by the app:
        { "app": "<AppName>", "version": N, ...settings..., "samples": [ { "path", "name" } ], "activeSample": i }
    The store keeps the list shown in the Session combo (key = file name), which one is selected,
    and saves both in the plugin state. It does not know the app's settings: the app gives
    snapshot / apply functions.

    Rules (README "Sessions"):
    - Sessions of another app are refused ("app" names another app).
    - Suggested file name "<app>-<sample>-<date>.json", e.g. slicer-drums-2026-12-07T10-30-00.json.
    - Samples: absolute path, else the same name next to the session file; missing ones reported.
    - Import: multi-select, only the chosen files; the first one becomes the current session.
    - x removes from the list only (the file is kept). Picking the current session again reloads it.
    - Switching sessions never starts or stops playback (the app swaps its sample library).
    - Presets (README "Presets"): four sessions inside the app, without samples. Call addPreset() for
      each in the constructor, after setting `looksValid`. They are in the list from the first start and in
      states saved before they existed; one removed with x stays removed. The plugin state keeps only the
      names of the removed ones, never the presets, so a new version can improve them.

    Threading: message thread, except toState / fromState, which hosts may call from their own
    thread (see snippets/TimedMessageLock.h); the list is guarded by `lock`.
*/
#pragma once

#include <JuceHeader.h>
#include <map>

namespace ixi
{
class SessionStore
{
public:
    struct Entry { juce::File file; juce::var data; bool preset = false; };

    explicit SessionStore (juce::String appNameToUse) : appName (std::move (appNameToUse)) {}

    // ---- what the app provides ------------------------------------------------------
    std::function<juce::var()> snapshot;                                       // current state as a session object
    std::function<bool (const juce::var&, const juce::File&)> apply;          // apply a session (file = where it came from)
    std::function<bool (const juce::var&)> looksValid;                         // extra checks (required keys), optional

    juce::StringArray olderNames;   // names the app had before: their sessions open too. Set it before addPreset / fromState

    // ---- list -------------------------------------------------------------------------
    juce::CriticalSection lock;
    std::map<juce::String, Entry> sessions;   // ordered by file name, as shown in the combo
    juce::String selected;                    // key of the current session, empty = none

    /** Is the last message given (by select, remove, importFiles, or to a `done`) an error? For the red toast:
        toast.show (message, store.messageIsError). Message thread. */
    bool messageIsError = false;

    juce::StringArray displayNames() const
    {
        juce::StringArray names;
        for (auto& [key, e] : sessions) names.add (key.upToLastOccurrenceOf (".json", false, true));
        return names;
    }
    int selectedIndex() const
    {
        int i = 0;
        for (auto& [key, e] : sessions) { if (key == selected) return i; ++i; }
        return -1;
    }
    juce::String keyAt (int index) const
    {
        if (index < 0 || index >= (int) sessions.size()) return {};
        return std::next (sessions.begin(), index)->first;
    }

    /** Adds a session that comes inside the app. `fileName` is its name in presets/, e.g. "1 Calm.json":
        it is the text in the combo and its id in saved states, so do not rename it once released.
        False (and nothing added) if it is not a session of this app or it carries samples. */
    bool addPreset (const juce::String& fileName, const void* jsonData, int jsonSize)
    {
        const auto data = juce::JSON::parse (juce::String::fromUTF8 (static_cast<const char*> (jsonData), jsonSize));
        const bool ok = isSessionObject (data) && data["app"].isString() && ! data.hasProperty ("samples");
        jassert (ok);
        if (! ok) return false;
        const juce::ScopedLock sl (lock);
        presets[fileName] = data;
        sessions[fileName] = { juce::File(), data, true };
        return true;
    }

    bool isSessionObject (const juce::var& v) const
    {
        if (! v.isObject()) return false;
        const auto app = v["app"];
        if (app.isString() && ! app.toString().equalsIgnoreCase (appName) && ! olderNames.contains (app.toString(), true))
            return false;   // another app's session
        return looksValid == nullptr || looksValid (v);
    }

    /** Applies a stored session; returns the message for the status / toast. */
    juce::String select (int index, const juce::StringArray& missingSamples = {})
    {
        messageIsError = false;
        const auto key = keyAt (index);
        if (key.isEmpty()) return {};
        Entry e;
        {
            const juce::ScopedLock sl (lock);
            e = sessions[key];
        }
        const bool applied = apply != nullptr && apply (e.data, e.file);
        messageIsError = ! applied || ! missingSamples.isEmpty();
        if (! applied) return "Could not apply session \"" + niceName (key) + "\".";
        {
            const juce::ScopedLock sl (lock);
            selected = key;
        }
        auto msg = "Session \"" + niceName (key) + "\" loaded.";
        if (! missingSamples.isEmpty()) msg << " Missing: " << missingSamples.joinIntoString (", ") << ".";
        return msg;
    }

    juce::String remove (int index)
    {
        messageIsError = false;
        const juce::ScopedLock sl (lock);
        const auto key = keyAt (index);
        if (key.isEmpty()) return {};
        const bool wasPreset = sessions[key].preset;
        sessions.erase (key);
        if (wasPreset) removedPresets.addIfNotAlreadyThere (key);
        else if (presets.count (key) > 0 && ! removedPresets.contains (key))
            sessions[key] = { juce::File(), presets[key], true };   // a file of the user with the preset's name had taken its place: it comes back
        if (selected == key) selected = {};
        if (wasPreset) return "Removed the preset \"" + niceName (key) + "\" from the list.";
        return "Removed \"" + niceName (key) + "\" from the list (the file is kept).";
    }

    // ---- files ------------------------------------------------------------------------
    /** "<app>-<base>-<date>.json"; base = the active sample's name, cleaned (or "session"). */
    juce::String suggestedFileName (const juce::String& sampleName) const
    {
        auto base = sampleName.upToLastOccurrenceOf (".", false, false).toLowerCase();
        juce::String clean;
        bool lastUnderscore = false;
        for (auto c : base)
        {
            const bool ok = juce::CharacterFunctions::isLetterOrDigit (c) && c < 128;
            if (ok || c == '_' || c == '-') { clean += c; lastUnderscore = false; }
            else if (! lastUnderscore)      { clean += '_'; lastUnderscore = true; }
        }
        if (clean.isEmpty()) clean = "session";
        return appName.toLowerCase() + "-" + clean + "-" + juce::Time::getCurrentTime().formatted ("%Y-%m-%dT%H-%M-%S") + ".json";
    }

    /** On Linux JUCE gives the dialog (zenity 4.1.2 or later) no file name when the folder is not there, for instance without a Documents folder. */
    static void useFolderThatExists (juce::File& folder)
    {
        if (! folder.isDirectory()) folder = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    }

    /** Save dialog; on success the file joins the list and becomes the current session. */
    void saveWithDialog (std::unique_ptr<juce::FileChooser>& chooser, juce::File& lastDirectory,
                         const juce::String& sampleName, std::function<void (const juce::String& message)> done)
    {
        useFolderThatExists (lastDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Save " + appName + " session",
                                                       lastDirectory.getChildFile (suggestedFileName (sampleName)), "*.json;*.JSON");   // upper case too: README §10
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, &lastDirectory, done] (const juce::FileChooser& fc)
                              {
                                  auto f = fc.getResult();
                                  if (f == juce::File()) return;
                                  f = f.withFileExtension ("json");
                                  const auto data = snapshot != nullptr ? snapshot() : juce::var();
                                  if (! f.replaceWithText (juce::JSON::toString (data)))
                                  {
                                      messageIsError = true;
                                      done ("Could not write \"" + f.getFileName() + "\".");
                                      return;
                                  }
                                  lastDirectory = f.getParentDirectory();
                                  {
                                      const juce::ScopedLock sl (lock);
                                      sessions[f.getFileName()] = { f, data };
                                      selected = f.getFileName();
                                  }
                                  messageIsError = false;
                                  done ("Saved \"" + f.getFileName() + "\".");
                              });
    }

    /** Adds session files to the list (from the dialog, or dropped on the window); returns the message.
        indexToSelect: the first one added, or -1. */
    juce::String importFiles (const juce::Array<juce::File>& files, int& indexToSelect)
    {
        juce::String firstKey;
        juce::StringArray skipped;
        int count = 0;
        for (const auto& f : files)
        {
            const auto parsed = juce::JSON::parse (f.loadFileAsString());   // keep the var alive
            if (! isSessionObject (parsed)) { skipped.add (f.getFileName()); continue; }
            const juce::ScopedLock sl (lock);
            sessions[f.getFileName()] = { f, parsed };
            if (firstKey.isEmpty()) firstKey = f.getFileName();
            ++count;
        }
        auto msg = count == 0 ? juce::String ("Nothing imported.")
                              : "Imported " + juce::String (count) + (count > 1 ? " sessions." : " session.");
        messageIsError = ! skipped.isEmpty();
        if (messageIsError) msg << " Not " << appName << " sessions: " << skipped.joinIntoString (", ") << ".";
        indexToSelect = -1;
        int i = 0;
        for (auto& [key, e] : sessions) { if (key == firstKey) indexToSelect = i; ++i; }
        return msg;
    }

    /** Import dialog (several files). Returns via `done` the index to select, or -1. */
    void importWithDialog (std::unique_ptr<juce::FileChooser>& chooser, juce::File& lastDirectory,
                           std::function<void (int indexToSelect, const juce::String& message)> done)
    {
        useFolderThatExists (lastDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Import " + appName + " session(s)", lastDirectory, "*.json;*.JSON");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectMultipleItems,
                              [this, &lastDirectory, done] (const juce::FileChooser& fc)
                              {
                                  const auto picked = fc.getResults();
                                  if (picked.isEmpty()) return;
                                  lastDirectory = picked.getFirst().getParentDirectory();
                                  int index = -1;
                                  const auto msg = importFiles (picked, index);
                                  done (index, msg);
                              });
    }

    // ---- samples ----------------------------------------------------------------------
    /** The file of a { path, name } of a session: the path if it exists, else the name next to the session file.
        Not there: an empty File, and `name` says what to look for. For the samples and the background image. */
    static juce::File resolveFile (const juce::var& item, const juce::File& sessionFile, juce::String& name)
    {
        const auto path = item["path"].toString();
        name = item["name"].toString();
        if (name.isEmpty()) name = path.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false);
        if (juce::File::isAbsolutePath (path) && juce::File (path).existsAsFile()) return juce::File (path);
        if (sessionFile != juce::File() && name.isNotEmpty() && sessionFile.getSiblingFile (name).existsAsFile())
            return sessionFile.getSiblingFile (name);   // moved together with the session file
        return {};
    }

    /** Resolves "samples": [{path, name}] of a session. `missing` gets the names not found. */
    static juce::Array<juce::File> resolveSamples (const juce::var& session, const juce::File& sessionFile,
                                                   juce::StringArray& missing, int& activeIndex)
    {
        juce::Array<juce::File> files;
        missing.clear();
        activeIndex = -1;
        const auto list = session["samples"];   // keep the var alive while iterating
        const auto* arr = list.getArray();
        if (arr == nullptr) return files;
        const int wanted = (int) session.getProperty ("activeSample", 0);
        for (int i = 0; i < arr->size(); ++i)
        {
            juce::String name;
            const auto f = resolveFile ((*arr)[i], sessionFile, name);
            if (f == juce::File()) { if (name.isNotEmpty()) missing.add (name); continue; }
            if (i == wanted) activeIndex = files.size();
            files.add (f);
        }
        if (activeIndex < 0 && ! files.isEmpty()) activeIndex = 0;
        return files;
    }

    static juce::var sampleEntry (const juce::File& f)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("path", f.getFullPathName());
        o->setProperty ("name", f.getFileName());
        return juce::var (o);
    }

    // ---- plugin state ---------------------------------------------------------------
    void toState (juce::ValueTree& state) const
    {
        const juce::ScopedLock sl (lock);
        juce::Array<juce::var> list;
        for (auto& [key, e] : sessions)
        {
            if (e.preset) continue;   // it comes with the app
            auto* o = new juce::DynamicObject();
            o->setProperty ("key", key);
            o->setProperty ("file", e.file.getFullPathName());
            o->setProperty ("data", e.data);
            list.add (juce::var (o));
        }
        state.setProperty ("sessions", juce::JSON::toString (juce::var (list), true), nullptr);
        state.setProperty ("selectedSession", selected, nullptr);
        state.setProperty ("removedPresets", juce::JSON::toString (juce::var (removedPresets), true), nullptr);
    }

    void fromState (const juce::ValueTree& state)
    {
        if (! state.hasProperty ("sessions")) return;
        const juce::ScopedLock sl (lock);
        sessions.clear();
        removedPresets.clear();
        const auto removed = juce::JSON::parse (state["removedPresets"].toString());   // absent in older states: none
        if (const auto* names = removed.getArray())
            for (const auto& n : *names) removedPresets.addIfNotAlreadyThere (n.toString());
        for (auto& [key, data] : presets)
            if (! removedPresets.contains (key)) sessions[key] = { juce::File(), data, true };
        const auto parsed = juce::JSON::parse (state["sessions"].toString());   // keep alive while iterating
        if (const auto* list = parsed.getArray())
            for (const auto& item : *list)
            {
                const auto key = item["key"].toString();
                const auto path = item["file"].toString();
                if (key.isEmpty() || ! isSessionObject (item["data"])) continue;
                sessions[key] = { juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File(), item["data"] };
            }
        selected = state["selectedSession"].toString();
        if (sessions.find (selected) == sessions.end()) selected = {};
    }

    static juce::String niceName (const juce::String& key) { return key.upToLastOccurrenceOf (".json", false, true); }

private:
    juce::String appName;
    std::map<juce::String, juce::var> presets;   // as they come with the app
    juce::StringArray removedPresets;             // taken off the list with x
};
} // namespace ixi
