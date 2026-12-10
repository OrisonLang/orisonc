#pragma once

#include "orison/diagnostics/diagnostic_bag.hpp"
#include "orison/lowering/function_lowering_session.hpp"
#include "orison/lowering/loop_lowering_support.hpp"
#include "orison/lowering/lowering_emission_context.hpp"
#include "orison/syntax/module_parser.hpp"

#include <sstream>
#include <string>
#include <vector>

namespace orison::lowering {

auto lower_enclosing_function_return_statement(
    syntax::StatementSyntax const& statement,
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    diagnostics::DiagnosticBag& diagnostics,
    std::ostringstream& output
) -> StatementFlow;

auto emit_owned_cleanup_record_local_cleanups_for_names(
    LoweringEmissionContext const& context,
    FunctionLoweringSession& session,
    std::ostringstream& output,
    std::vector<std::string> const& owner_names
) -> bool;

}  // namespace orison::lowering
