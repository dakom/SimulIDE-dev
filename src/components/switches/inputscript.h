/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <functional>
#include <vector>

#include "e-element.h"

// Scripted input for a control (button, encoder), so a circuit can be exercised headless.
// The script is a list of "<time> <action>" items separated by ';' or ',', times from the start
// of the simulation with a unit (s, ms, us), for example "100ms press; 150ms release".
// Each action is passed to the owner's callback at its time.
class InputScript : public eElement
{
    public:
        InputScript( QString id, std::function<void(QString)> action );
        ~InputScript();

        void stamp() override;
        void runEvent() override;

        QString script() { return m_script; }
        void setScript( QString s ) { m_script = s; }

        // Parse a script: false (and error set) if it's malformed
        static bool parse( QString script, std::vector<std::pair<uint64_t,QString>>* items, QString* error );

    private:
        void schedule();

        std::function<void(QString)> m_action;

        QString m_script;
        std::vector<std::pair<uint64_t,QString>> m_items;
        size_t m_next;
};
