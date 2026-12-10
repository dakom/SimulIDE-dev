/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE contributors                           *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QString>

// Something the simulation carries on with but the user should know (a fuse blew, a signal
// too weak for its input): one "WARNING <source>: <text>" line in the output panel under the
// circuit, and on stderr (headless runs). Never a dialog. Callers say it once per run.
void simWarning( QString source, QString text );
