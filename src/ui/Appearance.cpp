#include "Appearance.h"
#include "Theme.h"

namespace nova
{
static const juce::Colour accents[] = { juce::Colour (0xff38c9b4), juce::Colour (0xff9b7ae0), juce::Colour (0xffff6f91),
                                        juce::Colour (0xff8fd14f), juce::Colour (0xff4f9dff), juce::Colour (0xffffb347) };

Appearance& Appearance::get()
{
    static Appearance a;
    return a;
}

const juce::StringArray& Appearance::accentNames()
{
    static const juce::StringArray names { "Teal", "Violet", "Pink", "Lime", "Blue", "Amber" };
    return names;
}

juce::Colour Appearance::accent()         { return accents[get().accentIndex]; }

juce::Colour Appearance::panel()
{
    auto& a = get();
    return Palette::panel.withAlpha (a.hasBackdrop() ? a.panelOpacity : 1.0f);
}

juce::Colour Appearance::lane()
{
    auto& a = get();
    return Palette::background.withAlpha (a.hasBackdrop() ? a.panelOpacity * 0.55f : 1.0f);
}

juce::Colour Appearance::laneSelected()
{
    auto& a = get();
    return Palette::panel.withAlpha (a.hasBackdrop() ? a.panelOpacity * 0.7f : 1.0f);
}

//==============================================================================
void Appearance::load (juce::PropertiesFile* p)
{
    props = p;
    if (props == nullptr)
        return;

    backdrop = (Backdrop) juce::jlimit (1, 5, props->getIntValue ("lw.backdrop", (int) Backdrop::aurora));
    customImagePath = juce::File (props->getValue ("lw.customImage"));
    dim = (float) juce::jlimit (0.0, 0.9, props->getDoubleValue ("lw.dim", 0.2));
    panelOpacity = (float) juce::jlimit (0.12, 1.0, props->getDoubleValue ("lw.panelOpacity", 0.38));
    // One-time nudge towards the glassier look people asked for.
    if (props->getIntValue ("nova.glassVersion", 0) < 1)
    {
        panelOpacity = juce::jmin (panelOpacity, 0.38f);
        props->setValue ("nova.glassVersion", 1);
    }
    accentIndex = juce::jlimit (0, (int) std::size (accents) - 1, props->getIntValue ("lw.accent", 0));

    if (backdrop == Backdrop::custom && ! customImagePath.existsAsFile())
        backdrop = Backdrop::aurora;
}

void Appearance::changed()
{
    if (props != nullptr)
    {
        props->setValue ("lw.backdrop", (int) backdrop);
        props->setValue ("lw.customImage", customImagePath.getFullPathName());
        props->setValue ("lw.dim", (double) dim);
        props->setValue ("lw.panelOpacity", (double) panelOpacity);
        props->setValue ("lw.accent", accentIndex);
        props->saveIfNeeded();
    }
    sendChangeMessage();
}

void Appearance::setBackdrop (Backdrop b)           { backdrop = b; changed(); }
void Appearance::setCustomImage (const juce::File& f)  { customImagePath = f; backdrop = Backdrop::custom; changed(); }
void Appearance::setBackdropDim (float v)           { dim = juce::jlimit (0.0f, 0.9f, v); changed(); }
void Appearance::setPanelOpacity (float v)          { panelOpacity = juce::jlimit (0.12f, 1.0f, v); changed(); }
void Appearance::setAccentIndex (int i)             { accentIndex = juce::jlimit (0, (int) std::size (accents) - 1, i); changed(); }

//==============================================================================
static void softGlow (juce::Graphics& g, float cx, float cy, float radius, juce::Colour c, float alpha)
{
    juce::ColourGradient grad (c.withAlpha (alpha), cx, cy, c.withAlpha (0.0f), cx + radius, cy, true);
    g.setGradientFill (grad);
    g.fillEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
}

static void paintAurora (juce::Graphics& g, float w, float h)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff050912), 0, 0, juce::Colour (0xff0b1424), 0, h, false));
    g.fillAll();
    softGlow (g, w * 0.18f, h * 0.30f, w * 0.55f, juce::Colour (0xff1fd1b0), 0.55f);
    softGlow (g, w * 0.62f, h * 0.18f, w * 0.50f, juce::Colour (0xff6a5cff), 0.50f);
    softGlow (g, w * 0.92f, h * 0.55f, w * 0.45f, juce::Colour (0xff2fa8ff), 0.40f);
    softGlow (g, w * 0.40f, h * 0.95f, w * 0.60f, juce::Colour (0xffd04bd8), 0.30f);
}

static void paintMidnight (juce::Graphics& g, float w, float h)
{
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff02040a), 0, 0, juce::Colour (0xff0d1630), 0, h, false));
    g.fillAll();
    softGlow (g, w * 0.75f, h * 1.05f, w * 0.7f, juce::Colour (0xff2a4cd6), 0.35f);

    juce::Random rng (42);
    for (int i = 0; i < 260; ++i)
    {
        auto x = rng.nextFloat() * w, y = rng.nextFloat() * h;
        auto size = 0.6f + rng.nextFloat() * 1.6f;
        g.setColour (juce::Colours::white.withAlpha (0.15f + rng.nextFloat() * 0.6f));
        g.fillEllipse (x, y, size, size);
    }
}

static void paintSynthwave (juce::Graphics& g, float w, float h)
{
    auto horizon = h * 0.58f;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0c0420), 0, 0, juce::Colour (0xff5a1a78), 0, horizon, false));
    g.fillRect (0.0f, 0.0f, w, horizon);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff160528), 0, horizon, juce::Colour (0xff05010d), 0, h, false));
    g.fillRect (0.0f, horizon, w, h - horizon);

    // Sun with horizontal cut stripes
    auto r = juce::jmin (w, h) * 0.26f, cx = w * 0.5f, cy = horizon - r * 0.15f;
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path clip;
        clip.addRectangle (0.0f, 0.0f, w, horizon);
        for (int i = 0; i < 8; ++i)
        {
            auto y = cy + r * (0.15f + 0.1f * (float) i);
            clip.addRectangle (0.0f, y, w, 1.5f + (float) i * 1.1f);
        }
        clip.setUsingNonZeroWinding (false);
        g.reduceClipRegion (clip);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffd05a), cx, cy - r, juce::Colour (0xffff3d8b), cx, cy + r, false));
        g.fillEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f);
    }
    softGlow (g, cx, horizon, w * 0.45f, juce::Colour (0xffff3d8b), 0.22f);

    // Perspective grid
    g.setColour (juce::Colour (0xffc04bff).withAlpha (0.45f));
    for (int i = -14; i <= 14; ++i)
        g.drawLine (cx + (float) i * w * 0.012f, horizon, cx + (float) i * w * 0.14f, h, 1.0f);
    for (int i = 1; i < 12; ++i)
    {
        auto t = (float) i / 12.0f;
        g.drawHorizontalLine ((int) (horizon + (h - horizon) * t * t), 0.0f, w);
    }
}

juce::Image Appearance::render (int width, int height) const
{
    width = juce::jmax (1, width);
    height = juce::jmax (1, height);
    juce::Image img (juce::Image::ARGB, width, height, true);
    juce::Graphics g (img);
    auto w = (float) width, h = (float) height;

    switch (backdrop)
    {
        case Backdrop::aurora:    paintAurora (g, w, h); break;
        case Backdrop::midnight:  paintMidnight (g, w, h); break;
        case Backdrop::synthwave: paintSynthwave (g, w, h); break;
        case Backdrop::custom:
        {
            g.fillAll (juce::Colours::black);
            auto src = juce::ImageFileFormat::loadFrom (customImagePath);
            if (src.isValid())
            {
                // Cover: fill the window, crop the overflow, keep the aspect ratio.
                auto scale = juce::jmax (w / (float) src.getWidth(), h / (float) src.getHeight());
                auto dw = (float) src.getWidth() * scale, dh = (float) src.getHeight() * scale;
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (src, juce::Rectangle<float> ((w - dw) * 0.5f, (h - dh) * 0.5f, dw, dh));
            }
            break;
        }
        case Backdrop::plain:
        default:
            g.fillAll (Palette::background);
            return img;
    }

    // Dim so the interface stays readable, with a gentle vignette.
    g.setColour (juce::Colours::black.withAlpha (dim));
    g.fillAll();
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, w * 0.5f, h * 0.5f,
                                             juce::Colours::black.withAlpha (0.35f), 0.0f, 0.0f, true));
    g.fillAll();
    return img;
}

} // namespace nova
