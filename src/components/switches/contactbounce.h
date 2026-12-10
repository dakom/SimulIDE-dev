/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <functional>
#include <random>
#include <vector>

#include "e-element.h"

// A mechanical contact that chatters when it changes state: after the first touch (or break)
// it opens and closes again a number of times, at random moments within the bounce time, and
// then stays in its new state. The random sequence is seeded from the element id at every start,
// so a simulation repeats exactly. With a bounce time of 0 the contact switches cleanly.
// The owner applies the contact state (sets its resistors) in the apply callback.
class ContactBounce : public eElement
{
    public:
        ContactBounce( QString id, std::function<void(bool)> apply );
        ~ContactBounce();

        void initialize() override;
        void runEvent() override;

        // Move the contact to a new state: bounces if it changes while the simulation runs
        void set( bool closed );
        // Set the state at once, without bouncing (initial state at stamp)
        void reset( bool closed );

        double bounceTime() { return m_time; }
        void setBounceTime( double t ) { m_time = t > 0 ? t : 0; }

        int  bounces() { return m_count; }
        void setBounces( int n ) { m_count = n > 0 ? n : 0; }

    private:
        std::function<void(bool)> m_apply;

        double m_time;     // Seconds
        int    m_count;    // Extra open/close pairs on each change

        int  m_target;     // Final state, -1: unknown
        bool m_state;      // State of the contact now

        std::vector<uint64_t> m_toggles; // Absolute times of the pending toggles
        size_t m_next;

        std::mt19937 m_rng;
};
