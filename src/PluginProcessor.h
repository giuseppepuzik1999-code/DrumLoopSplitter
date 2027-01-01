#pragma once
#include "Kit.h"

class Processor final : public juce::AudioProcessor, public juce::ChangeBroadcaster, private juce::AsyncUpdater, private juce::Timer
{
public:
    Processor();
    ~Processor() override;

    static constexpr int firstNote = 60;        // C5 in FL Studio, the Z key of the typing keyboard
    enum Mode { Drums, Slices };

    // ---- loop and kit (message thread) ----
    void load (const juce::File&);              // asynchronous
    bool loadBlocking (const juce::File&);      // for the self test
    void reslice (bool keepMarkers);            // after a grouping or sensitivity change
    void setSlicePositions (std::vector<int>);  // after a manual marker edit
    Kit::Ptr getKit() const;
    void editPad (int index, const std::function<void (Pad&)>&);
    void mergePads (int from, int into);
    void moveSlice (int slice, int toPad);      // toPad == -1 makes a new drum
    bool isBusy() const { return busy; }
    juce::String getMessage() const { return message; }

    std::atomic<float> sensitivity { 0.5f }, grouping { 0.5f };
    Mode getMode() const { return modeParam->getIndex() == 0 ? Drums : Slices; }
    void setMode (Mode);

    // ---- export ----
    static juce::File exportRoot();
    juce::File exportFolder() const;
    juce::File writePad (int index) const;
    juce::File writeSlice (int index) const;
    juce::File writeLoop() const;                        // the whole loop, untouched
    juce::File writeMidi() const;
    juce::Array<juce::File> writeAllPads() const;

    // ---- auditioning ----
    void audition (int index);                  // pad or slice, depending on the mode
    void toggleLoop();
    bool isLoopPlaying() const { return loopPosition.load() >= 0; }
    double getLoopPosition() const { return loopPosition.load(); }  // samples of the loop, -1 when stopped
    std::array<std::atomic<juce::uint32>, 128> noteCount {};         // drives the pad flashes

    juce::AudioProcessorValueTreeState params;
    juce::Point<int> editorSize { 1000, 680 };

    // ---- AudioProcessor ----
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Drum Loop Splitter"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    std::optional<juce::String> getNameForMidiNoteNumber (int note, int channel) override;   // shown in the host's piano roll
    juce::VST3ClientExtensions* getVST3ClientExtensions() override;
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    struct Voice
    {
        Kit::Ptr kit; AudioPtr keep;                       // whatever owns the samples
        const juce::AudioBuffer<float>* source = nullptr;
        double position = 0, step = 1; int end = 0;
        float gain = 0, release = 1, releaseStep = 0;
        int note = -1; juce::uint32 age = 0; bool loop = false, fades = false;
    };

    void publish (Kit::Ptr);
    void startJob (std::function<Kit::Ptr()>);
    Kit::Ptr analyse (LoopPtr, std::vector<int>* positions, const Kit* previous) const;
    LoopPtr readFile (const juce::File&, juce::String& error) const;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void noteOn (int note, float velocity);
    void startVoice (const Voice&);
    void renderVoices (juce::AudioBuffer<float>&, int start, int count);
    juce::File writeWav (const juce::String& name, const juce::AudioBuffer<float>&, double rate) const;

    juce::AudioFormatManager formats;
    juce::AudioParameterFloat *gainParam, *pitchParam;
    juce::AudioParameterBool* gateParam;
    juce::AudioParameterChoice* modeParam;

    mutable juce::CriticalSection kitLock;                 // never taken on the audio thread
    Kit::Ptr kit;
    juce::SpinLock audioLock;                              // try-locked on the audio thread
    Kit::Ptr audioKit;
    juce::ReferenceCountedArray<Kit> alive;                // so the audio thread never frees a kit

    juce::ThreadPool pool { 1 };
    std::atomic<int> generation { 0 };
    juce::CriticalSection resultLock;
    Kit::Ptr pending; bool finished = false; juce::String pendingMessage, message;
    std::vector<int> manualPositions; bool manual = false;
    std::atomic<bool> busy { false }; bool resliceQueued = false;

    struct NoteNames; std::unique_ptr<NoteNames> noteNames;

    std::array<Voice, 48> voices;
    juce::uint32 voiceAge = 0;
    double hostRate = 44100.0;
    std::atomic<double> loopPosition { -1.0 };
    juce::AbstractFifo commandFifo { 64 }; std::array<int, 64> commands {};
    juce::LinearSmoothedValue<float> outputGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
