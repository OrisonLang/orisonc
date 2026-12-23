#pragma once

#include "orison/pipeline/compile_pipeline.hpp"

namespace orison::pipeline {

auto reject_runtime_indexed_member_cleanup_with_missing_bindings(
    CompilePipelineResult& result,
    CompilePipelineOptions const& options
) -> bool;

auto runtime_indexed_cleanup_mutation_error_text(
    RuntimeIndexedCleanupFunctionIrModuleRewriteMutationState const& state,
    bool rewrite_execution_enabled,
    bool cleanup_required
) -> std::string;

auto runtime_indexed_member_cleanup_mutation_error_text(
    RuntimeIndexedCleanupFunctionIrModuleRewriteMutationState const& state,
    bool rewrite_execution_enabled,
    bool cleanup_required
) -> std::string;

auto run_llvm_emission_stage(
    CompilePipeline const& pipeline,
    std::filesystem::path const& source_path,
    CompilePipelineOptions const& options
) -> CompilePipelineResult;

auto run_object_emission_stage(
    CompilePipeline const& pipeline,
    std::filesystem::path const& source_path,
    CompilePipelineOptions const& options
) -> CompilePipelineResult;

}  // namespace orison::pipeline
