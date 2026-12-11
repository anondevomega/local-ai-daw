// Headless test runner: runs every juce::UnitTest in the "Nova" category.

#include <tracktion_engine/tracktion_engine.h>

namespace nova::tests
{
tracktion::Engine* engine = nullptr;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    tracktion::Engine engine { "NovaTests" };
    nova::tests::engine = &engine;

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runTestsInCategory ("Nova");

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    nova::tests::engine = nullptr;
    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
