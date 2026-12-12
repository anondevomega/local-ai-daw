#include "Session.h"

namespace nova
{
static const juce::Identifier trackKindProperty ("novaKind");
static const juce::Identifier legacyTrackKindProperty ("loopwrightKind"); // songs saved before the rename to Nova

Session::Session (te::Engine& e) : engine (e)
{
    newSong();
}

Session::~Session()
{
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
    listeners.call ([] (Listener& l) { l.songReplaced(); });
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
        p->flushPluginStateToValueTree();

    te::EditFileOperations ops (*edit);

    if (! ops.writeToFile (target, false))
        return juce::Result::fail ("Could not write " + target.getFullPathName());

    if (asFile != juce::File())
        edit->editFileRetriever = [target] { return target; };

    edit->resetChangedStatus();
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
}

void Session::sendKeyboardNote (int note, int velocity)
{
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

} // namespace nova
