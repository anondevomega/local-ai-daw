// Automation curve commands: read, write and clear automation envelopes for track volume, pan
// and any device parameter. All values are normalised 0 to 1 (matching get_parameters / set_parameter).

#include "CommandHelpers.h"

namespace nova
{
namespace
{
using namespace detail;
using P = Schema::Property;

const P trackArg  { "track", "integer", "Track index, 0 = first track (see get_song_state)", true };
const P deviceArg { "device", "integer", "Device index on the track's chain (omit for track volume or pan)" };
const P paramArg  { "parameter", "string", "Parameter: 'volume' (default), 'pan', or a device parameter index, id or name when device is set" };

te::AutomatableParameter* resolveAutomationParam (te::AudioTrack& t, const Args& a, juce::String& error)
{
    if (a.has ("device"))
    {
        auto devices = Session::getDevices (t);
        auto di = a.integer ("device", -1);
        if (! juce::isPositiveAndBelow (di, devices.size()))
        {
            error = "No device at index " + juce::String (di) + " on track '" + t.getName() + "'";
            return nullptr;
        }
        auto* dev = devices.getUnchecked (di);
        auto params = dev->getAutomatableParameters();
        auto which = a.get ("parameter");
        if (which.isInt() || which.isInt64() || which.isDouble())
        {
            auto pi = (int) which;
            if (juce::isPositiveAndBelow (pi, params.size()))
                return params.getUnchecked (pi);
        }
        auto wanted = which.toString().trim();
        if (wanted.isEmpty())
        {
            error = "Specify 'parameter' (index, id or name) when automating a device";
            return nullptr;
        }
        if (wanted.containsOnly ("0123456789"))
        {
            auto pi = wanted.getIntValue();
            if (juce::isPositiveAndBelow (pi, params.size()))
                return params.getUnchecked (pi);
        }
        for (auto* ap : params)
            if (ap->paramID == wanted || ap->getParameterName().equalsIgnoreCase (wanted))
                return ap;
        te::AutomatableParameter* match = nullptr;
        for (auto* ap : params)
            if (ap->getParameterName().containsIgnoreCase (wanted))
            {
                if (match != nullptr)
                {
                    error = "Ambiguous parameter '" + wanted + "' on device '" + dev->getName() + "'";
                    return nullptr;
                }
                match = ap;
            }
        if (match == nullptr)
            error = "No parameter matches '" + wanted + "' on device '" + dev->getName() + "'";
        return match;
    }

    auto wanted = a.string ("parameter", "volume").trim().toLowerCase();
    auto* vol = t.getVolumePlugin();
    if (vol == nullptr)
    {
        error = "Track '" + t.getName() + "' has no volume/pan stage";
        return nullptr;
    }
    if (wanted.isEmpty() || wanted == "volume" || wanted == "vol")
        return vol->volParam.get();
    if (wanted == "pan")
        return vol->panParam.get();

    error = "For track automation use parameter 'volume' or 'pan', or pass 'device' for a plugin parameter";
    return nullptr;
}

juce::var describeCurve (Session& s, int trackIndex, const Args& a, te::AutomatableParameter& ap)
{
    auto& curve = ap.getCurve();
    juce::Array<juce::var> pts;
    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        auto beat = s.secondsToBeats (curve.getPointTime (i).inSeconds());
        auto raw = curve.getPointValue (i);
        auto norm = (double) juce::jlimit (0.0f, 1.0f, ap.valueRange.convertTo0to1 (raw));
        pts.add (obj ({ { "beat", beat },
                        { "value", norm },
                        { "display", ap.valueToString (raw) },
                        { "curve", (double) curve.getPointCurve (i) } }));
    }

    auto out = obj ({ { "track", trackIndex },
                      { "parameter", ap.getParameterName() },
                      { "parameter_id", ap.paramID },
                      { "point_count", pts.size() },
                      { "points", pts } });
    if (a.has ("device"))
        out.getDynamicObject()->setProperty ("device", a.integer ("device", -1));
    return out;
}

} // namespace

void registerAutomationCommands (CommandApi& api)
{
    api.add ({ "get_automation",
               "Reads the automation curve points (beat, normalised value 0-1, curve) for a track's volume, pan, or any device parameter.",
               Schema::object ({ trackArg, deviceArg, paramArg }), false,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* ap = resolveAutomationParam (*t, a, error);
                   FAIL_IF_NULL (ap)
                   return CommandResult::success (describeCurve (s, a.integer ("track", 0), a, *ap));
               } });

    api.add ({ "set_automation_points",
               "Writes automation breakpoints for a track's volume, pan, or any device parameter. Values are normalised 0 to 1. Replaces existing points by default (set replace=false to add). One undo step.",
               Schema::object ({ trackArg, deviceArg, paramArg,
                                 P { "points", "array", "Breakpoints to write", true,
                                     Schema::array (Schema::object ({ P { "beat", "number", "Position in beats (>= 0)", true, range (0, 1e6) },
                                                                      P { "value", "number", "Normalised value 0 to 1", true, range (0, 1) },
                                                                      P { "curve", "number", "Segment bend -1 to 1 (0 = linear)", false, range (-1, 1) } })) },
                                 P { "replace", "boolean", "Clear existing curve first (default true)" } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* ap = resolveAutomationParam (*t, a, error);
                   FAIL_IF_NULL (ap)
                   auto* pts = a.get ("points").getArray();
                   if (pts == nullptr)
                       return CommandResult::failure ("points must be an array");

                   struct Pt { double beat; float norm; float bend; };
                   std::vector<Pt> parsed;
                   parsed.reserve ((size_t) pts->size());
                   for (int i = 0; i < pts->size(); ++i)
                   {
                       Args pa ((*pts)[i]);
                       auto beat = pa.number ("beat", -1.0);
                       if (beat < 0.0)
                           return CommandResult::failure ("Point " + juce::String (i) + " needs beat >= 0");
                       auto norm = (float) juce::jlimit (0.0, 1.0, pa.number ("value", 0.0));
                       auto bend = (float) juce::jlimit (-1.0, 1.0, pa.number ("curve", 0.0));
                       parsed.push_back ({ beat, norm, bend });
                   }

                   auto* um = &s.getUndoManager();
                   auto& curve = ap->getCurve();
                   if (a.boolean ("replace", true))
                       curve.clear (um);

                   for (auto& pt : parsed)
                   {
                       auto time = te::TimePosition::fromSeconds (s.beatsToSeconds (pt.beat));
                       auto raw = ap->valueRange.convertFrom0to1 (pt.norm);
                       curve.addPoint (time, raw, pt.bend, um);
                   }

                   s.getEdit().getAutomationRecordManager().setReadingAutomation (true);
                   return CommandResult::success (describeCurve (s, a.integer ("track", 0), a, *ap));
               } });

    api.add ({ "clear_automation",
               "Clears automation points for a track's volume, pan, or device parameter (all points, or only those between start_beats and end_beats).",
               Schema::object ({ trackArg, deviceArg, paramArg,
                                 P { "start_beats", "number", "Optional range start in beats", false, range (0, 1e6) },
                                 P { "end_beats", "number", "Optional range end in beats", false, range (0, 1e6) } }), true,
               [] (Session& s, const Args& a)
               {
                   juce::String error;
                   auto* t = trackFrom (s, a, error);
                   FAIL_IF_NULL (t)
                   auto* ap = resolveAutomationParam (*t, a, error);
                   FAIL_IF_NULL (ap)

                   auto* um = &s.getUndoManager();
                   auto& curve = ap->getCurve();
                   if (a.has ("start_beats") && a.has ("end_beats"))
                   {
                       auto sb = juce::jmax (0.0, a.number ("start_beats", 0.0));
                       auto eb = juce::jmax (sb, a.number ("end_beats", sb));
                       curve.removePointsInRegion ({ te::TimePosition::fromSeconds (s.beatsToSeconds (sb)),
                                                     te::TimePosition::fromSeconds (s.beatsToSeconds (eb)) }, um);
                   }
                   else
                   {
                       curve.clear (um);
                   }

                   return CommandResult::success (describeCurve (s, a.integer ("track", 0), a, *ap));
               } });
}

} // namespace nova
