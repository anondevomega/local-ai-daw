// Headless test runner: runs every juce::UnitTest in the "Loopwright" category.

#include <tracktion_engine/tracktion_engine.h>

namespace loopwright::tests
{
tracktion::Engine* engine = nullptr;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    tracktion::Engine engine { "LoopwrightTests" };
    loopwright::tests::engine = &engine;

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runTestsInCategory ("Loopwright");

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    loopwright::tests::engine = nullptr;
    std::cout << (failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
