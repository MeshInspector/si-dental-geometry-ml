#pragma once
#include <chrono>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// one measured pipeline stage; child entries detail a part of the previous top-level entry
// and are excluded from totals
struct TimingEntry
{
    std::string name;
    float seconds = 0.f;
    bool child = false;
};
using Timings = std::vector<TimingEntry>;

// appends the time from construction to stop()/destruction to the list as one entry
class StageTimer
{
public:
    StageTimer( Timings& timings, std::string name )
        : timings_( timings ), name_( std::move( name ) ), start_( std::chrono::steady_clock::now() )
    {}
    ~StageTimer() { stop(); }

    void stop()
    {
        if ( stopped_ )
            return;
        stopped_ = true;
        const float seconds =
            std::chrono::duration<float>( std::chrono::steady_clock::now() - start_ ).count();
        timings_.push_back( { std::move( name_ ), seconds, false } );
    }

private:
    Timings& timings_;
    std::string name_;
    std::chrono::steady_clock::time_point start_;
    bool stopped_ = false;
};

// wall clock of one whole run, reported next to the stages it is made of
class TotalTimer
{
public:
    TotalTimer() : start_( std::chrono::steady_clock::now() ) {}

    float seconds() const
    {
        return std::chrono::duration<float>( std::chrono::steady_clock::now() - start_ ).count();
    }

private:
    std::chrono::steady_clock::time_point start_;
};

// one-line summary of one processed scan, ready for the console / the log:
//   Timings [JawLower]: occlusal direction 2.13 s, segmentation 11.02 s, total 25.40 s
// the listed stages are parts of totalSeconds and are not expected to add up to it: the total is the
// wall clock of the whole run, so everything not called out separately (loading the scan, growing the
// segments, painting the scene, ...) is counted in it and in none of them
inline std::string formatTimings( const std::string& what, const Timings& timings, float totalSeconds )
{
    std::ostringstream os;
    os << std::fixed << std::setprecision( 2 ) << "Timings";
    if ( !what.empty() )
        os << " [" << what << "]";
    os << ':';
    for ( const TimingEntry& entry : timings )
        os << ' ' << entry.name << ' ' << entry.seconds << " s,";
    os << " total " << totalSeconds << " s";
    return os.str();
}
