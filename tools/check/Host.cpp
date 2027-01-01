// Usage: DlsHostCheck <plugin.vst3> <state file written by DlsCheck>
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>
using namespace juce;
int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    if (argc < 3) return 2;
    const auto cwd = File::getCurrentWorkingDirectory();
    VST3PluginFormat format; OwnedArray<PluginDescription> types; String error;
    format.findAllTypesForFile (types, cwd.getChildFile (String::fromUTF8 (argv[1])).getFullPathName());
    if (types.isEmpty()) { std::cout << "FAIL  no plugin found\n"; return 1; }
    AudioPluginFormatManager manager; manager.addFormat (std::make_unique<VST3PluginFormat>());
    auto plugin = manager.createPluginInstance (*types[0], 48000, 512, error);
    MemoryBlock state;
    if (plugin == nullptr || ! cwd.getChildFile (String::fromUTF8 (argv[2])).loadFileAsData (state)) { std::cout << "FAIL  " << error << "\n"; return 1; }
    const bool before = plugin->getNameForMidiNoteNumber (60, 1).has_value();
    XmlElement wrapper ("VST3PluginState");                // the form in which JUCE hosts keep a VST3 state
    wrapper.createNewChildElement ("IComponent")->addTextElement (state.toBase64Encoding());
    AudioProcessor::copyXmlToBinary (wrapper, state);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    StringArray names; for (int n = 60; n < 72; ++n) if (auto name = plugin->getNameForMidiNoteNumber (n, 1)) names.add (*name);
    std::cout << types[0]->name << " " << types[0]->version << ", names from C5: " << names.joinIntoString (", ") << "\n";
    const bool ok = ! before && names.size() > 2;
    std::cout << (ok ? "ok    " : "FAIL  ") << "the built VST3 hands its drum names to the host" << std::endl;
    return ok ? 0 : 1;
}
