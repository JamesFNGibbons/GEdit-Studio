#pragma once

#include <juce_core/juce_core.h>

#include <atomic>

namespace gedit::browser
{

/** Recursive filename search on a background thread.

    start() cancels any running search and begins a new one; the message thread collects hits in
    batches with takeNewResults() (e.g. from a timer), so the UI never blocks on the file system.
    A query matches a file when every whitespace-separated word appears in its name (case ignored). */
class FileSearch : private juce::Thread
{
public:
    FileSearch();
    ~FileSearch() override;

    void start(const juce::File& root, const juce::String& query, const juce::String& audioWildcard,
               int maxResults = 2000);
    void cancel();

    /** Moves hits found since the last call into `dest`. Returns true if any were added. */
    bool takeNewResults(juce::Array<juce::File>& dest);

    bool isSearching() const { return isThreadRunning(); }
    /** True when the search stopped early because it reached maxResults. */
    bool reachedLimit() const noexcept { return limitReached.load(); }

private:
    void run() override;

    juce::File root;
    juce::StringArray words;
    juce::String wildcard;
    int limit = 2000;

    juce::CriticalSection lock;
    juce::Array<juce::File> pending; // guarded by lock
    std::atomic<bool> limitReached{false};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FileSearch)
};

} // namespace gedit::browser
