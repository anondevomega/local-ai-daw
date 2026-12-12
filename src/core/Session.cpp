#include "Session.h"
#include "AifcAudioFormat.h"
#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace nova
{
static const juce::Identifier trackKindProperty ("novaKind");
static const juce::Identifier legacyTrackKindProperty ("loopwrightKind"); // songs saved before the rename to Nova

struct Session::LiveMidiMonitor final : public te::PhysicalMidiInputDevice::Listener
{
    explicit LiveMidiMonitor (Session& s) : owner (s) {}
    void handleIncomingMidiMessage (const juce::MidiMessage& msg) override
    {
        if (msg.isNoteOn (false))
            owner.setLiveNoteBit (msg.getNoteNumber(), true);
        else if (msg.isNoteOff (true))
            owner.setLiveNoteBit (msg.getNoteNumber(), false);
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            owner.liveNotesLo.store (0, std::memory_order_relaxed);
            owner.liveNotesHi.store (0, std::memory_order_relaxed);
        }
    }
    Session& owner;
};

void Session::attachMidiMonitors()
{
    if (midiMonitor == nullptr)
        return;
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (auto* phys = dynamic_cast<te::PhysicalMidiInputDevice*> (d.get()))
        {
            phys->removeListener (midiMonitor.get());
            phys->addListener (midiMonitor.get());
        }
}

void Session::detachMidiMonitors()
{
    if (midiMonitor == nullptr)
        return;
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (auto* phys = dynamic_cast<te::PhysicalMidiInputDevice*> (d.get()))
            phys->removeListener (midiMonitor.get());
}

Session::Session (te::Engine& e) : engine (e)
{
    auto& fm = engine.getAudioFileFormatManager();
    // getNamedFormat falls back to the default (WAV) format when the name is unknown, so compare the name it returns.
    if (auto* known = fm.getNamedFormat ("AIFC audio file"); known == nullptr || known->getFormatName() != "AIFC audio file")
        fm.addFormat ([] { return new AifcAudioFormat(); }, false, false);

    midiMonitor = std::make_unique<LiveMidiMonitor> (*this);
    attachMidiMonitors();

    newSong();
}

Session::~Session()
{
    detachMidiMonitors();
    if (edit != nullptr)
        edit->getTransport().stop (false, true);
}

juce::File Session::defaultSongFile()
{
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Nova");
    return dir.getNonexistentChildFile ("Untitled", ".novasong", false);
}

void Session::setEdit (std::unique_ptr<te::Edit> newEdit)
{
    if (edit != nullptr)
        edit->getTransport().stop (false, true);

    edit = std::move (newEdit);
    edit->playInStopEnabled = true;
    edit->getTransport().ensureContextAllocated();
    cachedLoopRange = edit->getTransport().getLoopRange();
    cachedLooping = edit->getTransport().looping.get();
    cachedPosition = edit->getTransport().getPosition();
    listeners.call ([] (Listener& l) { l.songReplaced(); });
}

void Session::beginRender()
{
    if (edit != nullptr)
    {
        auto& tc = edit->getTransport();
        cachedLoopRange = tc.getLoopRange();
        cachedLooping = tc.looping.get();
        cachedPosition = tc.getPosition();
    }
    renderInProgress = true;
}

void Session::endRender()
{
    renderInProgress = false;
}

te::TimeRange Session::getLoopRange() const
{
    if (renderInProgress.load() || edit == nullptr)
        return cachedLoopRange;

    cachedLoopRange = edit->getTransport().getLoopRange();
    return cachedLoopRange;
}

bool Session::isLooping() const
{
    if (renderInProgress.load() || edit == nullptr)
        return cachedLooping;

    cachedLooping = edit->getTransport().looping.get();
    return cachedLooping;
}

te::TimePosition Session::getTransportPosition() const
{
    if (renderInProgress.load() || edit == nullptr)
        return cachedPosition;

    cachedPosition = edit->getTransport().getPosition();
    return cachedPosition;
}

bool Session::isPlaying() const
{
    if (renderInProgress.load() || edit == nullptr)
        return false;

    return edit->getTransport().isPlaying();
}

bool Session::isRecording() const
{
    if (renderInProgress.load() || edit == nullptr)
        return false;

    return edit->getTransport().isRecording();
}

void Session::newSong (const juce::File& file)
{
    auto target = file == juce::File() ? defaultSongFile() : file;
    auto newEdit = te::createEmptyEdit (engine, target);

    // Tracktion starts a new Edit with one default track; a new song starts empty.
    for (auto* t : te::getAudioTracks (*newEdit))
        newEdit->deleteTrack (t);

    setEdit (std::move (newEdit));
    edit->getUndoManager().clearUndoHistory();
}

juce::Result Session::openSong (const juce::File& file)
{
    if (! file.existsAsFile())
        return juce::Result::fail ("No song file at " + file.getFullPathName());

    auto loaded = te::loadEditFromFile (engine, file);

    if (loaded == nullptr)
        return juce::Result::fail ("Could not read " + file.getFileName());

    setEdit (std::move (loaded));
    auto& props = engine.getPropertyStorage().getPropertiesFile();
    props.setValue ("nova.lastSongFile", file.getFullPathName());
    props.saveIfNeeded();
    return juce::Result::ok();
}

juce::Result Session::saveSong (const juce::File& asFile)
{
    auto target = asFile == juce::File() ? getSongFile() : asFile;

    if (! target.getParentDirectory().createDirectory())
        return juce::Result::fail ("Could not create folder " + target.getParentDirectory().getFullPathName());

    // Ask every hosted plugin for its current state now, so patches and settings changed since the last
    // automatic flush (a Dynamics knob, a loaded patch) are in the file.
    for (auto* p : te::getAllPlugins (*edit, false))
        flushPluginState (*p);

    te::EditFileOperations ops (*edit);

    if (! ops.writeToFile (target, false))
        return juce::Result::fail ("Could not write " + target.getFullPathName());

    if (asFile != juce::File())
        edit->editFileRetriever = [target] { return target; };

    edit->resetChangedStatus();
    auto& props = engine.getPropertyStorage().getPropertiesFile();
    props.setValue ("nova.lastSongFile", target.getFullPathName());
    props.saveIfNeeded();
    return juce::Result::ok();
}

juce::File Session::getSongFile() const
{
    return edit->editFileRetriever ? edit->editFileRetriever() : juce::File();
}

//==============================================================================
juce::Array<te::AudioTrack*> Session::getTracks() const
{
    return te::getAudioTracks (*edit);
}

te::AudioTrack* Session::getTrack (int index) const
{
    auto tracks = getTracks();
    return juce::isPositiveAndBelow (index, tracks.size()) ? tracks.getUnchecked (index) : nullptr;
}

te::AudioTrack* Session::insertTrack (TrackKind kind, const juce::String& name)
{
    auto tracks = getTracks();
    auto* preceding = tracks.isEmpty() ? nullptr : static_cast<te::Track*> (tracks.getLast());
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint (nullptr, preceding), nullptr);

    if (track == nullptr)
        return nullptr;

    track->state.setProperty (trackKindProperty, kindToString (kind), &edit->getUndoManager());
    track->setName (name.isNotEmpty() ? name
                                      : (kind == TrackKind::midi ? "MIDI " : "Audio ") + juce::String (tracks.size() + 1));
    return track.get();
}

TrackKind Session::getKind (const te::Track& t)
{
    auto kind = t.state.getProperty (trackKindProperty, t.state.getProperty (legacyTrackKindProperty)).toString();
    return kind == "midi" ? TrackKind::midi : TrackKind::audio;
}

std::vector<te::Clip*> Session::getClipsInOrder (te::ClipTrack& t)
{
    std::vector<te::Clip*> clips (t.getClips().begin(), t.getClips().end());
    std::stable_sort (clips.begin(), clips.end(),
                      [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
    return clips;
}

Session::ClipLocation Session::findClip (te::EditItemID id) const
{
    if (! id.isValid())
        return {};

    auto tracks = getTracks();
    for (int t = 0; t < tracks.size(); ++t)
    {
        auto clips = getClipsInOrder (*tracks.getUnchecked (t));
        for (size_t c = 0; c < clips.size(); ++c)
            if (clips[c]->itemID == id)
                return { t, (int) c, clips[c] };

        auto slots = tracks.getUnchecked (t)->getClipSlotList().getClipSlots();
        for (int i = 0; i < slots.size(); ++i)
            if (auto* sc = slots.getUnchecked (i)->getClip(); sc != nullptr && sc->itemID == id)
                return { t, 0, sc, i };
    }
    return {};
}

juce::Array<te::Plugin*> Session::getDevices (te::AudioTrack& t)
{
    juce::Array<te::Plugin*> devices;

    for (auto* p : t.pluginList.getPlugins())
        if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr)
            devices.add (p);

    return devices;
}

int Session::getInsertIndex (te::AudioTrack& t, bool instrument)
{
    if (instrument)
        return 0;

    auto& list = t.pluginList;
    for (int i = 0; i < list.size(); ++i)
        if (dynamic_cast<te::VolumeAndPanPlugin*> (list[i]) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (list[i]) != nullptr)
            return i;

    return list.size();
}

static const char* keyboardDeviceName = "Nova Keyboard";

void Session::setLiveMidiTrack (te::AudioTrack* track)
{
    liveTrack = track;
    auto& dm = engine.getDeviceManager();

    // Nova's own virtual port, fed by the computer keyboard.
    bool hasKeyboard = false;
    for (auto& d : dm.getMidiInDevices())
        hasKeyboard = hasKeyboard || d->getName() == keyboardDeviceName;
    if (! hasKeyboard)
        [[maybe_unused]] auto r = dm.createVirtualMidiDevice (keyboardDeviceName);

    for (auto& midiIn : dm.getMidiInDevices())
    {
        midiIn->setMonitorMode (te::InputDevice::MonitorMode::automatic);
        if (midiIn->getName() == keyboardDeviceName)
            midiIn->setEnabled (true);
        else if (midiIn->getDeviceType() == te::InputDevice::physicalMidiDevice && ! userDisabledMidi.contains (midiIn->getName()))
            midiIn->setEnabled (true);
    }

    for (auto* instance : edit->getAllInputDevices())
    {
        auto type = instance->getInputDevice().getDeviceType();
        if (type != te::InputDevice::physicalMidiDevice && type != te::InputDevice::virtualMidiDevice)
            continue;

        for (auto target : instance->getTargets())
            if (track == nullptr || target != track->itemID)
            {
                instance->setRecordingEnabled (target, false);
                [[maybe_unused]] auto r = instance->removeTarget (target, nullptr);
            }

        if (track != nullptr)
        {
            if (! instance->getTargets().contains (track->itemID))
                [[maybe_unused]] auto r = instance->setTarget (track->itemID, false, nullptr, 0);
            // Armed: pressing Record captures what is played into a clip on this track.
            instance->setRecordingEnabled (track->itemID, true);
        }
    }

    edit->restartPlayback();
    attachMidiMonitors();
}

void Session::setLiveNoteBit (int note, bool on) noexcept
{
    if (note < 0 || note > 127)
        return;
    auto& target = note < 64 ? liveNotesLo : liveNotesHi;
    uint64_t bit = uint64_t { 1 } << (note & 63);
    if (on) target.fetch_or (bit, std::memory_order_relaxed);
    else    target.fetch_and (~bit, std::memory_order_relaxed);
}

bool Session::isLiveMidiNoteActive (int note) const noexcept
{
    if (note < 0 || note > 127)
        return false;
    uint64_t mask = (note < 64 ? liveNotesLo : liveNotesHi).load (std::memory_order_relaxed);
    return (mask & (uint64_t { 1 } << (note & 63))) != 0;
}

std::pair<uint64_t, uint64_t> Session::getLiveMidiNoteMask() const noexcept
{
    return { liveNotesLo.load (std::memory_order_relaxed), liveNotesHi.load (std::memory_order_relaxed) };
}

void Session::sendKeyboardNote (int note, int velocity)
{
    setLiveNoteBit (note, velocity > 0);
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (d->getName() == keyboardDeviceName)
            if (auto* v = dynamic_cast<te::VirtualMidiInputDevice*> (d.get()))
            {
                auto msg = velocity > 0 ? juce::MidiMessage::noteOn (1, juce::jlimit (0, 127, note), (juce::uint8) juce::jlimit (1, 127, velocity))
                                        : juce::MidiMessage::noteOff (1, juce::jlimit (0, 127, note));
                msg.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
                v->handleIncomingMidiMessage (msg, te::MPESourceID {});
                return;
            }
}

void Session::refreshMidiPorts()
{
    auto count = juce::MidiInput::getAvailableDevices().size();
    if (knownMidiPorts >= 0 && count != knownMidiPorts)
    {
        engine.getDeviceManager().rescanMidiDeviceList();
        setLiveMidiTrack (liveTrack);
    }
    knownMidiPorts = count;
}

juce::var Session::describeMidiInputs() const
{
    juce::Array<juce::var> out;
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", d->getName());
        o->setProperty ("enabled", d->isEnabled());
        o->setProperty ("kind", d->getDeviceType() == te::InputDevice::physicalMidiDevice ? "port"
                                : d->getName() == keyboardDeviceName ? "computer keyboard" : "virtual");
        out.add (juce::var (o));
    }
    return out;
}

bool Session::setMidiInputEnabled (const juce::String& name, bool enabled)
{
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (d->getName().equalsIgnoreCase (name))
        {
            d->setEnabled (enabled);
            if (enabled) userDisabledMidi.removeString (d->getName());
            else         userDisabledMidi.addIfNotAlreadyThere (d->getName());
            edit->restartPlayback();
            return true;
        }
    return false;
}

//==============================================================================
double Session::beatsToSeconds (double beats) const
{
    return edit->tempoSequence.toTime (te::BeatPosition::fromBeats (beats)).inSeconds();
}

double Session::secondsToBeats (double seconds) const
{
    return edit->tempoSequence.toBeats (te::TimePosition::fromSeconds (seconds)).inBeats();
}

int Session::getBeatsPerBar() const
{
    if (auto* ts = edit->tempoSequence.getTimeSig (0))
        return ts->numerator.get();

    return 4;
}

//==============================================================================
bool Session::hasEmptyJucePluginState (const juce::MemoryBlock& mb)
{
    if (mb.getSize() == 0)
        return true;

   #if JUCE_MAC
    if (CFDataRef cfData = CFDataCreateWithBytesNoCopy (kCFAllocatorDefault,
                                                        static_cast<const UInt8*> (mb.getData()),
                                                        (CFIndex) mb.getSize(),
                                                        kCFAllocatorNull))
    {
        CFPropertyListRef plist = CFPropertyListCreateWithData (kCFAllocatorDefault, cfData,
                                                                kCFPropertyListImmutable, nullptr, nullptr);
        CFRelease (cfData);
        if (plist != nullptr)
        {
            bool empty = false;
            if (CFGetTypeID (plist) == CFDictionaryGetTypeID())
            {
                auto* dict = static_cast<CFDictionaryRef> (plist);
                CFTypeRef val = CFDictionaryGetValue (dict, CFSTR ("jucePluginState"));
                if (val != nullptr && CFGetTypeID (val) == CFDataGetTypeID())
                    empty = (CFDataGetLength (static_cast<CFDataRef> (val)) == 0);
            }
            CFRelease (plist);
            return empty;
        }
    }
   #endif

    // Cross-platform XML plist check (also used by unit tests on Linux/macOS).
    auto text = mb.toString();
    if (text.contains ("<key>jucePluginState</key>"))
    {
        auto afterKey = text.fromFirstOccurrenceOf ("<key>jucePluginState</key>", false, false).trimStart();
        if (afterKey.startsWith ("<data/>"))
            return true;
        if (afterKey.startsWith ("<data>"))
        {
            auto inner = afterKey.fromFirstOccurrenceOf ("<data>", false, false)
                                 .upToFirstOccurrenceOf ("</data>", false, false).trim();
            if (inner.isEmpty())
                return true;
        }
    }

    return false;
}

static bool isUsableBase64State (const juce::String& base64)
{
    if (base64.isEmpty())
        return false;
    juce::MemoryBlock mb;
    if (! mb.fromBase64Encoding (base64))
        return false;
    return ! Session::hasEmptyJucePluginState (mb);
}

void Session::flushPluginState (te::Plugin& p)
{
    auto prevState = p.state.getProperty (te::IDs::state).toString();
    const bool prevUsable = isUsableBase64State (prevState);

    p.flushPluginStateToValueTree();

    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    auto* pi = ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
    if (pi == nullptr)
        return;

    auto flushedState = p.state.getProperty (te::IDs::state).toString();
    if (isUsableBase64State (flushedState))
        return;

    // Some plugins (notably Spitfire LABS / BBC SO AU/VST3) return an empty jucePluginState when
    // Tracktion calls suspendProcessing(true) before getStateInformation. Query directly on the
    // message thread while active, and retry once after pumping the message loop if needed.
    juce::MemoryBlock direct;
    pi->getStateInformation (direct);

    if (hasEmptyJucePluginState (direct))
    {
        if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
            if (mm->isThisTheMessageThread())
                mm->runDispatchLoopUntil (25);

        direct.reset();
        pi->getStateInformation (direct);
    }

    if (hasEmptyJucePluginState (direct))
    {
        direct.reset();
        pi->getCurrentProgramStateInformation (direct);
    }

    if (! hasEmptyJucePluginState (direct))
        p.state.setProperty (te::IDs::state, direct.toBase64Encoding(), &p.edit.getUndoManager());
    else if (prevUsable)
        p.state.setProperty (te::IDs::state, prevState, nullptr);
}

juce::File Session::extractSongFileFromCommandLine (const juce::String& commandLine)
{
    if (commandLine.trim().isEmpty())
        return {};

    // Finder passes the path as one string, spaces and all, so try the whole line before splitting it.
    juce::StringArray candidates;
    candidates.add (commandLine.trim().unquoted());
    candidates.addArray (juce::StringArray::fromTokens (commandLine, true));

    auto cwd = juce::File::getCurrentWorkingDirectory();

    for (auto& arg : candidates)
    {
        auto path = arg.trim().unquoted();
        if (path.isEmpty() || path.startsWith ("-"))
            continue;
        if (path.startsWith ("file://"))
            path = juce::URL::removeEscapeChars (path.fromFirstOccurrenceOf ("file://", false, false));

        juce::File f = juce::File::isAbsolutePath (path) ? juce::File (path) : cwd.getChildFile (path);
        if (f.existsAsFile() && (f.hasFileExtension ("novasong") || f.hasFileExtension ("lwsong")))
            return f;
    }

    return {};
}

} // namespace nova
