#include <juce_events/juce_events.h>

int main()
{
    // Message manager for components that post async messages (e.g. ChangeBroadcaster); torn down cleanly.
    juce::ScopedJuceInitialiser_GUI juce;

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure(false);
    runner.runTestsInCategory("GEdit");

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult(i)->failures;

    return failures > 0 ? 1 : 0;
}
