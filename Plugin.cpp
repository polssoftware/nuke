#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <cmath>

namespace
{
using namespace juce;
using State = AudioProcessorValueTreeState;
constexpr std::array<const char*, 5> ids { "bits", "rate", "crush", "mix", "out" };
constexpr std::array<const char*, 5> labels { "Bit Depth", "Sample Rate", "Nuke", "Mix", "Out" };

State::ParameterLayout parameters()
{
    State::ParameterLayout layout;
    layout.add(std::make_unique<AudioParameterInt>(ParameterID { ids[0], 1 }, labels[0], 1, 24, 24,
                                                  AudioParameterIntAttributes().withLabel("bits")));
    const auto add = [&](int index, NormalisableRange<float> range, float initial, const String& unit)
    {
        layout.add(std::make_unique<AudioParameterFloat>(ParameterID { ids[(size_t) index], 1 },
            labels[(size_t) index], range, initial, AudioParameterFloatAttributes().withLabel(unit)));
    };
    NormalisableRange<float> rate { 100.0f, 192000.0f,
        [](float lo, float hi, float position) { return lo * std::pow(hi / lo, position); },
        [](float lo, float hi, float hz) { return std::log(hz / lo) / std::log(hi / lo); } };
    layout.add(std::make_unique<AudioParameterFloat>(ParameterID { "rate", 1 }, "Sample Rate",
        rate, 192000.0f, AudioParameterFloatAttributes().withStringFromValueFunction(
            [](float hz, int) { return hz >= 191999.9f ? String("Native") :
                (hz >= 1000.0f ? String(hz / 1000.0f, 2) + " kHz" : String(roundToInt(hz)) + " Hz"); })));
    add(2, { 0.0f, 100.0f, 0.1f }, 0.0f, "%");
    add(3, { 0.0f, 100.0f, 0.1f }, 100.0f, "%");
    add(4, { -24.0f, 12.0f, 0.1f }, 0.0f, "dB");
    layout.add(std::make_unique<AudioParameterBool>(ParameterID { "bypass", 1 }, "Bypass", false));
    return layout;
}

class RateSlider final : public Slider
{
public:
    double proportionOfLengthToValue(double proportion) override
    {
        return proportion >= 1.0 ? 192000.0 : 100.0 * std::pow(native / 100.0, proportion);
    }

    double valueToProportionOfLength(double hz) override
    {
        return jlimit(0.0, 1.0, std::log(hz / 100.0) / std::log(native / 100.0));
    }

    double native = 44100.0;
};

class NukeEditor final : public AudioProcessorEditor, private LookAndFeel_V4, private Timer
{
public:
    NukeEditor(AudioProcessor& processor, State& state, const std::array<std::atomic<float>, 2>& peaks)
        : AudioProcessorEditor(processor), meterPeaks(peaks)
    {
        setLookAndFeel(this);
        LookAndFeel_V4::setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
        constexpr std::array<const char*, 5> tips {
            "Reduce amplitude resolution from 24 bits to 1 bit.",
            "Reduce the sample rate with sample-and-hold. Native follows the DAW.",
            "Add clipping, quantization and wavefolding. Full clockwise gives maximum destruction.",
            "Blend the dry input with the crushed signal.",
            "Set the final output gain." };
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            auto& knob = *knobs[i];
            knob.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
            knob.setTextBoxStyle(Slider::TextBoxBelow, true, 94, 18);
            knob.setTitle(labels[i]);
            knob.setTooltip(tips[i]);
            addAndMakeVisible(knob);
            attachments[i] = std::make_unique<State::SliderAttachment>(state, ids[i], knob);
            const auto* parameter = state.getParameter(ids[i]);
            knob.setDoubleClickReturnValue(true, parameter->convertFrom0to1(parameter->getDefaultValue()));
        }
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            knobs[i]->textFromValueFunction = [this, i](double value)
            {
                if (i == 0) return String(roundToInt(value)) + " bits";
                if (i == 1)
                {
                    if (value >= rate.native) return String("Native");
                    return value >= 1000.0 ? String(value / 1000.0, 2) + " kHz"
                                           : String(roundToInt(value)) + " Hz";
                }
                return String(value, i == 4 ? 1 : 0) + (i == 4 ? " dB" : "%");
            };
            knobs[i]->updateText();
        }

        bypass.setClickingTogglesState(true);
        bypass.setTooltip("Bypass NUKE, including output gain.");
        bypass.setTitle("Bypass");
        addAndMakeVisible(bypass);
        bypassAttachment = std::make_unique<State::ButtonAttachment>(state, "bypass", bypass);
        setResizable(true, true);
        getConstrainer()->setFixedAspectRatio(1.64);
        setResizeLimits(460, 280, 920, 561);
        setSize(560, 341);
        timerCallback();
        startTimerHz(24);
    }

    ~NukeEditor() override { stopTimer(); setLookAndFeel(nullptr); }

    void paint(Graphics& g) override
    {
        g.fillAll(Colour(0xff101c15));
        g.setColour(bypass.getToggleState() ? Colour(0xff929891) : Colour(0xff9ff750));
        g.setFont(FontOptions("Consolas", scale(36), Font::bold));
        g.drawText("NUKE", layout(23, 10, 150, 45), Justification::centredLeft);
        for (size_t i = 0; i < knobs.size(); ++i)
        {
            const auto bounds = knobs[i]->getBounds();
            g.setColour(bypass.getToggleState() ? Colour(0xffa4aaa3) : Colour(0xffe1e9df));
            g.setFont(FontOptions(scale(i == 2 ? 17 : 13), Font::bold));
            g.drawText(labels[i], bounds.getX(), bounds.getBottom() - 18 - scale(18),
                       bounds.getWidth(), scale(18), Justification::centred);
        }

        const auto meter = meterBounds();
        const auto bars = layout(174, 255, 15, 43);
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto lane = bars.withX(bars.getX() + channel * scale(8)).withWidth(scale(5));
            g.setColour(Colour(0xff383e39));
            g.fillRect(lane);
            const float db = Decibels::gainToDecibels(displayPeaks[(size_t) channel], -48.0f);
            const int fill = roundToInt(lane.getHeight() * jlimit(0.0f, 1.0f, (db + 48.0f) / 48.0f));
            g.setColour(bypass.getToggleState() ? Colour(0xff838c83)
                                               : (db >= 0.0f ? Colour(0xffff6143) : Colour(0xff8adb50)));
            g.fillRect(lane.withTop(lane.getBottom() - fill));
        }
        g.setColour(Colour(0xffa9b0a8));
        g.setFont(FontOptions(scale(9)));
        const auto ticks = meter.withRight(bars.getX() - scale(3));
        g.drawText("0 dB", ticks.withY(bars.getY() - scale(4)).withHeight(scale(12)), Justification::centredRight);
        g.drawText("-48", ticks.withY(bars.getBottom() - scale(9)).withHeight(scale(12)), Justification::centredRight);
    }
    void resized() override
    {
        knobs[0]->setBounds(layout(67, 99, 116, 135));
        knobs[1]->setBounds(layout(377, 99, 116, 135));
        knobs[2]->setBounds(layout(190, 65, 180, 169));
        knobs[3]->setBounds(layout(280, 242, 80, 86));
        knobs[4]->setBounds(layout(200, 242, 80, 86));
        bypass.setBounds(layout(500, 14, 36, 36));
    }

    Slider::SliderLayout getSliderLayout(Slider& slider) override
    {
        auto sliderLayout = LookAndFeel_V4::getSliderLayout(slider);
        sliderLayout.sliderBounds.removeFromBottom(scale(19));
        return sliderLayout;
    }
    void drawButtonBackground(Graphics& g, Button& button, const Colour&, bool over, bool down) override
    {
        const auto area = button.getLocalBounds().toFloat();
        g.setColour(Colour(over || down ? 0xff303831 : 0xff232824));
        g.fillEllipse(area.reduced(1.0f));
        const auto centre = area.getCentre();
        const float r = area.getWidth() * 0.25f;
        Path icon;
        icon.addCentredArc(centre.x, centre.y, r, r, 0.0f, 0.68f, 5.60f, true);
        icon.startNewSubPath(centre.x, centre.y - r * 1.22f);
        icon.lineTo(centre.x, centre.y + r * 0.04f);
        g.setColour(button.getToggleState() ? Colour(0xffdc6251) : Colour(0xffa1ff54));
        g.strokePath(icon, PathStrokeType(jmax(1.5f, r * 0.23f), PathStrokeType::curved, PathStrokeType::rounded));
    }

    void drawRotarySlider(Graphics& g, int x, int y, int w, int h, float position,
                          float start, float end, Slider& slider) override
    {
        const bool primary = &slider == knobs[2];
        const bool off = bypass.getToggleState();
        const float radius = 0.5f * (float) jmin(w, h) - (primary ? 10.0f : 4.0f);
        const auto centre = Rectangle<float>((float) x, (float) y, (float) w, (float) h).getCentre();
        const float angle = jmap(position, start, end);
        const auto arc = [&](float r, float from, float to, Colour colour, float width)
        {
            Path path;
            path.addCentredArc(centre.x, centre.y, r, r, 0.0f, from, to, true);
            g.setColour(colour);
            g.strokePath(path, PathStrokeType(width, PathStrokeType::curved, PathStrokeType::rounded));
        };
        const auto accent = off ? Colour(0xff929991) : (primary ? intensityColour(position) : Colour(0xff9ce659));
        arc(radius, start, end, Colour(0xff414943), primary ? 4.0f : 2.0f);
        if (position > 0.0f)
            arc(radius, start, angle, accent, primary ? 4.0f : 2.0f);
        if (primary && !off)
        {
            const float instability = jmax(0.0f, (position - 0.68f) / 0.32f);
            const int segments = position >= 0.999f ? 16 : 8;
            const float step = MathConstants<float>::twoPi / (float) segments;
            for (int i = 0; i < segments; ++i)
            {
                const float motion = std::sin(clock * (1.0f + 0.09f * (float) i) + (float) i * 1.8f);
                const float from = step * (float) i + clock * 0.13f + motion * instability * 0.15f;
                const float alpha = 0.13f + position * 0.20f + motion * (0.05f + 0.10f * instability);
                arc(radius + 5.0f + motion * instability * 2.6f, from, from + step * (0.32f + 0.26f * position),
                    accent.withAlpha(alpha), 1.0f + instability * (1.0f + motion * 0.7f));
            }
        }
        const auto cap = Rectangle<float>(radius * 1.52f, radius * 1.52f).withCentre(centre);
        g.setGradientFill(ColourGradient(Colour(0xff444b45), cap.getTopLeft(),
                                         Colour(0xff171a18), cap.getBottomRight(), false));
        g.fillEllipse(cap);
        g.setColour(Colour(0xff505851));
        g.drawEllipse(cap, 1.0f);
        g.setColour(accent);
        g.drawLine(Line<float>(centre.getPointOnCircumference(radius * 0.44f, angle),
                               centre.getPointOnCircumference(radius * 0.67f, angle)),
                   primary ? 3.5f : 2.0f);
    }

private:
    int scale(float value) const { return roundToInt(value * (float) getWidth() / 560.0f); }
    Rectangle<int> layout(int x, int y, int w, int h) const { return { scale(x), scale(y), scale(w), scale(h) }; }
    Rectangle<int> meterBounds() const { return layout(136, 247, 54, 59); }
    static Colour intensityColour(float value)
    {
        if (value < 0.45f)
            return Colour(0xff467847).interpolatedWith(Colour(0xffa9ff47), value / 0.45f);
        if (value < 0.73f)
            return Colour(0xffa9ff47).interpolatedWith(Colour(0xffffc63d), (value - 0.45f) / 0.28f);
        return Colour(0xffffc63d).interpolatedWith(Colour(0xffff402a), (value - 0.73f) / 0.27f);
    }

    void timerCallback() override
    {
        const auto native = getAudioProcessor()->getSampleRate();
        if (native >= 100.0 && native != rate.native)
        {
            rate.native = native;
            rate.updateText();
            rate.repaint();
        }
        const bool off = bypass.getToggleState();
        if (!off)
        {
            clock += 1.0f / 24.0f;
            knobs[2]->repaint();
        }
        if (off != wasBypassed)
        {
            wasBypassed = off;
            for (auto* knob : knobs)
            {
                knob->setColour(Slider::textBoxTextColourId, Colour(off ? 0xffa4aaa3 : 0xffddeddb));
                knob->repaint();
            }
            repaint();
        }
        for (size_t i = 0; i < displayPeaks.size(); ++i)
            displayPeaks[i] = jmax(meterPeaks[i].load(std::memory_order_relaxed), displayPeaks[i] * 0.85f);
        repaint(meterBounds());
    }

    Slider bits, crush, mix, out;
    RateSlider rate;
    std::array<Slider*, 5> knobs { &bits, &rate, &crush, &mix, &out };
    std::array<std::unique_ptr<State::SliderAttachment>, 5> attachments;
    TextButton bypass;
    std::unique_ptr<State::ButtonAttachment> bypassAttachment;
    TooltipWindow tooltips { this, 600 };
    const std::array<std::atomic<float>, 2>& meterPeaks;
    std::array<float, 2> displayPeaks {};
    float clock = 0.0f;
    bool wasBypassed = true;
};
class Nuke final : public AudioProcessor
{
public:
    Nuke() : AudioProcessor(BusesProperties().withInput("Input", AudioChannelSet::stereo(), true)
                                              .withOutput("Output", AudioChannelSet::stereo(), true)),
             state(*this, nullptr, "NUKE", parameters())
    {
        for (size_t i = 0; i < ids.size(); ++i)
            values[i] = state.getRawParameterValue(ids[i]);
        bypassValue = state.getRawParameterValue("bypass");
    }

    const String getName() const override { return "NUKE"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const String getProgramName(int) override { return {}; }
    void changeProgramName(int, const String&) override {}
    bool hasEditor() const override { return true; }
    AudioProcessorEditor* createEditor() override { return new NukeEditor(*this, state, peaks); }
    AudioProcessorParameter* getBypassParameter() const override { return state.getParameter("bypass"); }
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layout) const override
    {
        const auto output = layout.getMainOutputChannelSet();
        return (output == AudioChannelSet::mono() || output == AudioChannelSet::stereo())
            && output == layout.getMainInputChannelSet();
    }

    void prepareToPlay(double sampleRate, int) override
    {
        hostRate = (float) sampleRate;
        phase = 1.0f;
        held.fill(0.0f);
        dcMean.fill(0.0f);
        dcAlpha = 1.0f - std::exp(-MathConstants<float>::twoPi * 7.0f / hostRate);
        for (size_t i = 0; i < values.size(); ++i)
        {
            smoothed[i].reset(sampleRate, 0.015);
            const float initial = values[i]->load();
            smoothed[i].setCurrentAndTargetValue(i == 1 ? jmin(initial, hostRate) : initial);
        }
        bypassFade.reset(sampleRate, 0.008);
        bypassFade.setCurrentAndTargetValue(bypassValue->load());
    }

    void processBlock(AudioBuffer<float>& buffer, MidiBuffer&) override { process(buffer, false); }
    void processBlockBypassed(AudioBuffer<float>& buffer, MidiBuffer&) override { process(buffer, true); }

    void getStateInformation(MemoryBlock& data) override
    {
        if (auto xml = state.copyState().createXml())
            copyXmlToBinary(*xml, data);
    }

    void setStateInformation(const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary(data, size); xml && xml->hasTagName(state.state.getType()))
            state.replaceState(ValueTree::fromXml(*xml));
    }

private:
    static float quantize(float sample, float levels)
    {
        return std::round(sample * levels) / levels;
    }

    static float crushSample(float input, float drive, float fold, float levels, float amount)
    {
        const float bounded = jlimit(-1.0f, 1.0f, input);
        const float driven = jlimit(-1.0f, 1.0f, bounded * drive);
        const float saturated = driven * (1.0f + 0.35f * amount * (1.0f - driven * driven));
        const float folded = std::sin(driven * (1.0f + 7.0f * fold)
                                      + std::sin(bounded * 19.0f) * fold);
        return jmap(amount, input, quantize(jmap(fold, saturated, folded), levels));
    }

    void process(AudioBuffer<float>& buffer, bool hostBypassed)
    {
        const ScopedNoDenormals noDenormals;
        for (size_t i = 0; i < values.size(); ++i)
        {
            float target = values[i]->load(std::memory_order_relaxed);
            if (i == 1)
                target = jmin(target, hostRate);
            smoothed[i].setTargetValue(target);
        }
        bypassFade.setTargetValue(hostBypassed ? 1.0f : bypassValue->load(std::memory_order_relaxed));

        std::array<float, 2> blockPeaks {};
        const int channels = jmin(2, buffer.getNumChannels(), getTotalNumInputChannels());
        for (int channel = channels; channel < buffer.getNumChannels(); ++channel)
            buffer.clear(channel, 0, buffer.getNumSamples());
        const auto audio = buffer.getArrayOfWritePointers();
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            const float bits = smoothed[0].getNextValue();
            const float ratio = jmin(1.0f, smoothed[1].getNextValue() / hostRate);
            const float crush = smoothed[2].getNextValue() * 0.01f;
            const float wet = smoothed[3].getNextValue() * 0.01f;
            const float gain = Decibels::decibelsToGain(smoothed[4].getNextValue());
            const float bypass = bypassFade.getNextValue();

            phase += ratio;
            const bool capture = ratio >= 1.0f || phase >= 1.0f;
            if (capture)
                phase -= std::floor(phase);

            const bool reduceBits = bits < 24.0f;
            const bool active = reduceBits || ratio < 1.0f || crush > 0.0f;
            const float levels = reduceBits ? std::exp2(bits - 1.0f) : 1.0f;
            const float drive = 1.0f + 63.0f * crush * crush * crush;
            const float fold = jlimit(0.0f, 1.0f, (crush - 0.48f) / 0.52f);
            const float destructionLevels = crush > 0.0f ? std::exp2(jmap(crush, 13.0f, 1.0f)) : 1.0f;
            const float amount = crush * std::sqrt(crush);
            const float dcMix = jmax(jlimit(0.0f, 1.0f, 24.0f - bits),
                                  jmax(jlimit(0.0f, 1.0f, (1.0f - ratio) * 20.0f), jmin(1.0f, crush * 8.0f)));
            for (int channel = 0; channel < channels; ++channel)
            {
                const auto index = (size_t) channel;
                const float input = audio[channel][sample];
                const float dry = std::isfinite(input) ? input : 0.0f;
                if (capture)
                    {
                    const float limited = jlimit(-1.0f, 1.0f, dry);
                    const float standard = reduceBits ? quantize(limited, levels) : dry;
                    // Preserve exact silence while giving one-bit audio two nonzero levels.
                    const float oneBit = dry == 0.0f ? 0.0f : std::copysign(0.5f, dry);
                    held[index] = bits < 2.0f ? jmap(bits - 1.0f, oneBit, standard) : standard;
                }

                const float bounded = jlimit(-1.0f, 1.0f, held[index]);
                const float shaped = crush > 0.0f ? crushSample(bounded, drive, fold, destructionLevels, amount)
                                                  : bounded;
                dcMean[index] += dcAlpha * (shaped - dcMean[index]);
                const float damaged = jlimit(-1.0f, 1.0f, shaped - dcMix * dcMean[index]);
                const float mixed = active && wet > 0.0f
                    ? (wet >= 1.0f ? damaged : (1.0f - wet) * dry + wet * damaged) : dry;
                const float result = bypass >= 1.0f ? dry : (1.0f - bypass) * mixed * gain + bypass * dry;
                audio[channel][sample] = std::isfinite(result) ? result : 0.0f;
                blockPeaks[index] = jmax(blockPeaks[index], std::abs(audio[channel][sample]));
            }
        }
        if (channels == 1)
            blockPeaks[1] = blockPeaks[0];
        const float decay = std::exp(-4.0f * (float) buffer.getNumSamples() / hostRate);
        for (size_t i = 0; i < peaks.size(); ++i)
            peaks[i].store(jmax(blockPeaks[i], peaks[i].load(std::memory_order_relaxed) * decay),
                           std::memory_order_relaxed);
    }
    State state;
    std::array<std::atomic<float>*, 5> values {};
    std::atomic<float>* bypassValue = nullptr;
    std::array<SmoothedValue<float>, 5> smoothed;
    SmoothedValue<float> bypassFade;
    std::array<float, 2> held {}, dcMean {};
    std::array<std::atomic<float>, 2> peaks {};
    float dcAlpha = 0.001f;
    float hostRate = 44100.0f;
    float phase = 1.0f;
};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Nuke(); }
