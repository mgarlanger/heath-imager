//! \file test_main.cpp
//!
//! Test runner.
//!
//!   h17_tests [--verbose] [--list] [filter ...]
//!
//! Each filter is a substring; a test runs if its name contains any filter.
//! Sample-image tests read the H17_SAMPLES environment variable; see test_util.h.
//!

#include "test_framework.h"

#include <cstdio>
#include <cstring>
#include <iostream>

namespace test
{

std::vector<TestCase> &
registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

static int  currentFailures = 0;
static bool verboseFlag     = false;

void
reportFailure(const char *file, int line, const std::string &message)
{
    // only print the first few failures of a test to keep the output readable
    if (currentFailures < 100)
    {
        std::cout << "    " << file << ":" << line << ": " << message << std::endl;
    }
    else if (currentFailures == 100)
    {
        std::cout << "    ... further failures suppressed" << std::endl;
    }
    currentFailures++;
}

bool
verbose()
{
    return verboseFlag;
}

} // namespace test


static void
usage(const char *prog)
{
    std::cout << "Usage: " << prog << " [--verbose] [--list] [filter ...]\n"
              << "  filter   run only tests whose name contains this substring\n"
              << "Environment:\n"
              << "  H17_SAMPLES        directory searched recursively for *.h17disk sample images\n"
              << "  H17_SAMPLE_LIMIT   max images to use per sample test (default 12, 0 = all)\n"
              << "  H17_SAMPLE_TIMEOUT seconds before one image's check is killed as hung (default 30, 0 = none)\n";
}


int
main(int argc, char *argv[])
{
    std::vector<std::string> filters;
    bool                     list = false;

    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--verbose") || !strcmp(argv[i], "-v"))
        {
            test::verboseFlag = true;
        }
        else if (!strcmp(argv[i], "--list"))
        {
            list = true;
        }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h"))
        {
            usage(argv[0]);
            return 0;
        }
        else
        {
            filters.push_back(argv[i]);
        }
    }

    int passed = 0, failed = 0, skipped = 0;
    std::vector<std::string> failedNames;

    for (auto &tc : test::registry())
    {
        if (!filters.empty())
        {
            bool match = false;
            for (auto &f : filters)
            {
                match |= (strstr(tc.name, f.c_str()) != nullptr);
            }
            if (!match)
            {
                continue;
            }
        }

        if (list)
        {
            std::cout << tc.name << std::endl;
            continue;
        }

        std::cout << "[ RUN  ] " << tc.name << std::endl;
        test::currentFailures = 0;
        bool        wasSkipped = false;
        std::string skipReason;

        try
        {
            tc.fn();
        }
        catch (test::AbortTest &)
        {
        }
        catch (test::SkipTest &s)
        {
            wasSkipped = true;
            skipReason = s.reason;
        }
        catch (std::exception &e)
        {
            test::reportFailure(tc.file, tc.line, std::string("uncaught exception: ") + e.what());
        }
        catch (...)
        {
            test::reportFailure(tc.file, tc.line, "uncaught unknown exception");
        }

        if (test::currentFailures)
        {
            std::cout << "[ FAIL ] " << tc.name << " (" << test::currentFailures
                      << " failure(s))" << std::endl;
            failed++;
            failedNames.push_back(tc.name);
        }
        else if (wasSkipped)
        {
            std::cout << "[ SKIP ] " << tc.name << ": " << skipReason << std::endl;
            skipped++;
        }
        else
        {
            std::cout << "[  OK  ] " << tc.name << std::endl;
            passed++;
        }
    }

    if (list)
    {
        return 0;
    }

    std::cout << "\n" << passed << " passed, " << failed << " failed, "
              << skipped << " skipped" << std::endl;

    for (auto &n : failedNames)
    {
        std::cout << "  FAILED: " << n << std::endl;
    }

    return failed ? 1 : 0;
}
