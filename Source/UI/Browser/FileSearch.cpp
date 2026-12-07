#include "FileSearch.h"

#include <algorithm>

namespace gedit::browser
{

FileSearch::FileSearch() : juce::Thread("GEdit browser search") {}

FileSearch::~FileSearch() { cancel(); }

void FileSearch::start(const juce::File& rootFolder, const juce::String& query, const juce::String& audioWildcard,
                       int maxResults)
{
    cancel();

    root = rootFolder;
    words = juce::StringArray::fromTokens(query, true);
    words.removeEmptyStrings();
    wildcard = audioWildcard;
    limit = juce::jmax(1, maxResults);
    limitReached = false;

    {
        const juce::ScopedLock sl(lock);
        pending.clearQuick();
    }

    if (root.isDirectory() && !words.isEmpty())
        startThread(juce::Thread::Priority::low);
}

void FileSearch::cancel()
{
    // The iterator checks threadShouldExit() between entries, so this returns quickly.
    stopThread(4000);
}

bool FileSearch::takeNewResults(juce::Array<juce::File>& dest)
{
    const juce::ScopedLock sl(lock);
    if (pending.isEmpty())
        return false;

    dest.addArray(pending);
    pending.clearQuick();
    return true;
}

void FileSearch::run()
{
    int found = 0;
    const auto what = juce::File::findFiles | juce::File::ignoreHiddenFiles;
    const juce::WildcardFileFilter audioFilter(wildcard, {}, {});

    // Iterate every file (not just matching ones) so threadShouldExit() is checked often even in
    // big folders that contain no audio at all; cancelling stays quick.
    for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*", what,
                                                            juce::File::FollowSymlinks::noCycles))
    {
        if (threadShouldExit())
            return;

        const auto name = entry.getFile().getFileName();
        if (!audioFilter.isFileSuitable(entry.getFile()))
            continue;

        const bool matches = std::all_of(words.begin(), words.end(),
                                         [&](const juce::String& w) { return name.containsIgnoreCase(w); });
        if (!matches)
            continue;

        {
            const juce::ScopedLock sl(lock);
            pending.add(entry.getFile());
        }

        if (++found >= limit)
        {
            limitReached = true;
            return;
        }
    }
}

} // namespace gedit::browser
