#include "orison/lowering/llvm_ir_emitter.hpp"

#include "orison/lowering/addressable_binding.hpp"
#include "orison/lowering/concurrency_plan.hpp"
#include "orison/lowering/coroutine_plan.hpp"
#include "orison/lowering/dynamic_array_cleanup_plan.hpp"
#include "orison/lowering/dynamic_array_runtime.hpp"
#include "orison/lowering/function_lowering_state.hpp"
#include "orison/lowering/function_emitter.hpp"
#include "orison/lowering/interface_dispatch_emitter.hpp"
#include "orison/lowering/llvm_ir_verifier.hpp"
#include "orison/lowering/lowering_context.hpp"
#include "orison/lowering/member_call_receiver.hpp"
#include "orison/lowering/module_prelude.hpp"
#include "orison/lowering/module_symbol_registry.hpp"
#include "orison/lowering/runtime_index_expression.hpp"
#include "orison/lowering/source_type_queries.hpp"
#include "orison/lowering/string_constants.hpp"
#include "orison/lowering/syntax_traversal.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace orison::lowering {
namespace {

auto cleanup_local_name_part(std::string_view text) -> std::string {
    auto name = std::string {};
    name.reserve(text.size());
    for (auto character : text) {
        auto const allowed =
            (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') ||
            character == '.' ||
            character == '_';
        name.push_back(allowed ? character : '_');
    }
    return name;
}

auto can_emit_record_layout(syntax::RecordSyntax const& record, LoweredRecordLayout const& layout) -> bool {
    if (!record.generic_parameters.empty() || layout.fields.size() != record.fields.size()) {
        return false;
    }
    for (auto const& field : layout.fields) {
        if (field.llvm_type.empty() || field.llvm_type == "void") {
            return false;
        }
    }
    return true;
}

auto emit_record_layouts(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::string {
    auto output = std::ostringstream {};
    auto emitted_record_names = std::unordered_set<std::string> {};
    auto emitted_llvm_types = std::unordered_set<std::string> {};
    for (auto const& record : module.records) {
        auto layout = context.records.find(record.name);
        if (layout == context.records.end() || !can_emit_record_layout(record, layout->second)) {
            continue;
        }

        output << layout->second.llvm_type_name << " = type { ";
        for (auto index = std::size_t {0}; index < layout->second.fields.size(); ++index) {
            if (index > 0) {
                output << ", ";
            }
            output << layout->second.fields[index].llvm_type;
        }
        output << " }\n";
        emitted_record_names.insert(record.name);
        emitted_llvm_types.insert(layout->second.llvm_type_name);
    }

    auto instantiated_record_names = std::vector<std::string> {};
    for (auto const& [record_name, layout] : context.records) {
        if (emitted_record_names.contains(record_name) ||
            emitted_llvm_types.contains(layout.llvm_type_name)) {
            continue;
        }
        auto can_emit_layout = true;
        for (auto const& field : layout.fields) {
            if (field.llvm_type.empty() || field.llvm_type == "void") {
                can_emit_layout = false;
                break;
            }
        }
        if (can_emit_layout) {
            instantiated_record_names.push_back(record_name);
            emitted_llvm_types.insert(layout.llvm_type_name);
        }
    }
    std::ranges::sort(instantiated_record_names);
    for (auto const& record_name : instantiated_record_names) {
        auto const& layout = context.records.at(record_name);
        output << layout.llvm_type_name << " = type { ";
        for (auto index = std::size_t {0}; index < layout.fields.size(); ++index) {
            if (index > 0) {
                output << ", ";
            }
            output << layout.fields[index].llvm_type;
        }
        output << " }\n";
    }
    return output.str();
}

auto collect_emitted_record_type_symbols(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<GeneratedModuleSymbol> {
    auto symbols = std::vector<GeneratedModuleSymbol> {};
    auto emitted_record_names = std::unordered_set<std::string> {};
    auto emitted_llvm_types = std::unordered_set<std::string> {};
    for (auto const& record : module.records) {
        auto layout = context.records.find(record.name);
        if (layout == context.records.end() || !can_emit_record_layout(record, layout->second)) {
            continue;
        }
        symbols.push_back(GeneratedModuleSymbol {
            .symbol_name = layout->second.llvm_type_name,
            .category = "lowered record type",
            .line = record.line,
        });
        emitted_record_names.insert(record.name);
        emitted_llvm_types.insert(layout->second.llvm_type_name);
    }

    auto instantiated_record_names = std::vector<std::string> {};
    for (auto const& [record_name, layout] : context.records) {
        if (emitted_record_names.contains(record_name) ||
            emitted_llvm_types.contains(layout.llvm_type_name)) {
            continue;
        }
        auto can_emit_layout = true;
        for (auto const& field : layout.fields) {
            if (field.llvm_type.empty() || field.llvm_type == "void") {
                can_emit_layout = false;
                break;
            }
        }
        if (can_emit_layout) {
            instantiated_record_names.push_back(record_name);
            emitted_llvm_types.insert(layout.llvm_type_name);
        }
    }
    std::ranges::sort(instantiated_record_names);
    for (auto const& record_name : instantiated_record_names) {
        auto const& layout = context.records.at(record_name);
        symbols.push_back(GeneratedModuleSymbol {
            .symbol_name = layout.llvm_type_name,
            .category = "lowered instantiated record type",
            .line = 1,
        });
    }
    return symbols;
}

auto is_uninstantiated_generic_function(syntax::FunctionSyntax const& function) -> bool {
    return !function.generic_parameters.empty();
}

auto is_generic_receiver_pattern(
    syntax::TypeSyntax const& receiver_type,
    syntax::ModuleSyntax const& module
) -> bool {
    if (receiver_type.name == "DynamicArray" && receiver_type.generic_arguments.size() == 1) {
        auto const& argument = receiver_type.generic_arguments.front();
        return argument.generic_arguments.empty() && !argument.name.empty();
    }

    auto record = std::ranges::find_if(
        module.records,
        [&](syntax::RecordSyntax const& candidate) {
            return candidate.name == receiver_type.name;
        }
    );
    if (record == module.records.end() ||
        record->generic_parameters.size() != receiver_type.generic_arguments.size()) {
        return false;
    }
    for (auto index = std::size_t {0}; index < receiver_type.generic_arguments.size(); ++index) {
        auto const& argument = receiver_type.generic_arguments[index];
        if (argument.generic_arguments.empty() && argument.name == record->generic_parameters[index]) {
            return true;
        }
    }
    return false;
}

auto has_authorized_owned_cleanup_definition(
    semantics::OwnedCleanupImplementation const& implementation,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations
) -> bool {
    if (!implementation.proven ||
        !implementation.body.finite) {
        return false;
    }
    return std::ranges::any_of(
        authorizations,
        [&](semantics::OwnedCleanupLoweringAuthorization const& authorization) {
            return authorization.authorized &&
                authorization.site.source_type_name == implementation.source_type_name &&
                authorization.site.abi_symbol_name == implementation.abi_symbol_name;
        }
    );
}

auto has_runtime_indexed_cleanup_owned_cleanup_definition(
    semantics::OwnedCleanupImplementation const& implementation,
    LlvmIrEmissionOptions const& options
) -> bool {
    return options.enable_runtime_indexed_cleanup_semantic_owned_cleanup_emission &&
        implementation.origin == semantics::OwnedCleanupImplementationOrigin::semantic_candidate &&
        implementation.proven &&
        implementation.body.finite;
}

auto owned_cleanup_element_symbol(
    std::string_view source_type_name,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations
) -> std::optional<std::string> {
    if (is_scalar_or_nonowning_source_type(source_type_name)) {
        return std::nullopt;
    }
    auto match = std::ranges::find_if(
        implementations,
        [&](semantics::OwnedCleanupImplementation const& implementation) {
            return implementation.proven &&
                implementation.body.finite &&
                implementation.source_type_name == source_type_name;
        }
    );
    if (match == implementations.end()) {
        return std::nullopt;
    }
    return match->abi_symbol_name;
}

auto fixed_array_length_value(std::string_view source_type_name) -> std::optional<std::string> {
    constexpr auto prefix = std::string_view {"Array<"};
    if (!source_type_name.starts_with(prefix) || !source_type_name.ends_with(">")) {
        return std::nullopt;
    }

    auto arguments = split_top_level_generic_arguments(
        source_type_name.substr(prefix.size(), source_type_name.size() - prefix.size() - 1)
    );
    if (arguments.size() != 2 || arguments[1].empty()) {
        return std::nullopt;
    }

    auto const& length_text = arguments[1];
    if (!std::ranges::all_of(length_text, [](char character) {
            return character >= '0' && character <= '9';
        })) {
        return std::nullopt;
    }
    return length_text;
}

auto emit_dynamic_array_owned_cleanup_field_sequence(
    DynamicArrayDescriptorCleanupPlan const& plan,
    std::string_view field_pointer_name,
    std::string_view name_prefix,
    std::optional<std::string> const& element_drop_symbol
) -> std::string {
    auto output = std::ostringstream {};
    auto prefix = std::string {name_prefix};
    auto label_prefix = prefix;
    if (!label_prefix.empty() && label_prefix.front() == '%') {
        label_prefix.erase(label_prefix.begin());
    }
    output << "  " << prefix << ".descriptor = load " << dynamic_array_descriptor_llvm_type()
           << ", ptr " << field_pointer_name << "\n";
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".cleanup.data",
        prefix + ".descriptor",
        DynamicArrayDescriptorField::data
    );
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".cleanup.length",
        prefix + ".descriptor",
        DynamicArrayDescriptorField::length
    );
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".cleanup.capacity",
        prefix + ".descriptor",
        DynamicArrayDescriptorField::capacity
    );
    if (element_drop_symbol.has_value()) {
        output << "  br label %" << label_prefix << ".cleanup.entry\n";
        output << label_prefix << ".cleanup.entry:\n";
        output << "  br label %" << label_prefix << ".drop.walk\n";
        output << label_prefix << ".drop.walk:\n";
        output << "  " << prefix << ".drop.index = phi i64 [ 0, %" << label_prefix
               << ".cleanup.entry ], [ " << prefix << ".drop.next, %" << label_prefix
               << ".drop.body ]\n";
        output << "  " << prefix << ".drop.more = icmp ult i64 " << prefix
               << ".drop.index, " << prefix << ".cleanup.length\n";
        output << "  br i1 " << prefix << ".drop.more, label %" << label_prefix
               << ".drop.body, label %" << label_prefix << ".drop.done\n";
        output << label_prefix << ".drop.body:\n";
        output << emit_dynamic_array_element_address(
            plan,
            prefix + ".drop.element.addr",
            prefix + ".cleanup.data",
            prefix + ".drop.index"
        );
        output << "  call void @" << *element_drop_symbol << "(ptr "
               << prefix << ".drop.element.addr)\n";
        output << "  " << prefix << ".drop.next = add i64 " << prefix << ".drop.index, 1\n";
        output << "  br label %" << label_prefix << ".drop.walk\n";
        output << label_prefix << ".drop.done:\n";
    }
    output << "  call void @__orison_dynamic_array_deallocate(ptr " << prefix
           << ".cleanup.data, i64 " << plan.element_size_bytes << ", i64 "
           << prefix << ".cleanup.capacity)\n";
    output << emit_dynamic_array_descriptor_finalization(field_pointer_name);
    return output.str();
}

auto emit_record_field_drop_sequence(
    LoweredRecordLayout const& layout,
    LoweredRecordField const& field,
    std::string_view source_type_name,
    std::string_view drop_symbol
) -> std::string {
    auto output = std::ostringstream {};
    auto field_pointer_name = "%" + std::string {source_type_name} + ".drop." + field.name + ".addr";
    output << "  " << field_pointer_name << " = getelementptr " << layout.llvm_type_name
           << ", ptr %value, i32 0, i32 " << field.index << "\n";
    output << "  call void @" << drop_symbol << "(ptr " << field_pointer_name << ")\n";
    output << "  store " << field.llvm_type << " zeroinitializer, ptr " << field_pointer_name << "\n";
    return output.str();
}

auto emit_fixed_array_record_drop_field_sequence(
    LoweredRecordLayout const& layout,
    LoweredRecordField const& field,
    std::string_view source_type_name,
    std::string_view element_llvm_type_name,
    std::string_view length_value,
    std::string_view drop_symbol
) -> std::string {
    auto output = std::ostringstream {};
    auto field_pointer_name = "%" + std::string {source_type_name} + ".drop." + field.name + ".addr";
    auto prefix = "%" + std::string {source_type_name} + ".drop." + field.name;
    auto label_prefix = std::string {prefix};
    if (!label_prefix.empty() && label_prefix.front() == '%') {
        label_prefix.erase(label_prefix.begin());
    }

    output << "  " << field_pointer_name << " = getelementptr " << layout.llvm_type_name
           << ", ptr %value, i32 0, i32 " << field.index << "\n";
    output << "  br label %" << label_prefix << ".cleanup.entry\n";
    output << label_prefix << ".cleanup.entry:\n";
    output << "  br label %" << label_prefix << ".drop.walk\n";
    output << label_prefix << ".drop.walk:\n";
    output << "  " << prefix << ".drop.index = phi i64 [ 0, %" << label_prefix
           << ".cleanup.entry ], [ " << prefix << ".drop.next, %" << label_prefix
           << ".drop.body ]\n";
    output << "  " << prefix << ".drop.more = icmp ult i64 " << prefix
           << ".drop.index, " << length_value << "\n";
    output << "  br i1 " << prefix << ".drop.more, label %" << label_prefix
           << ".drop.body, label %" << label_prefix << ".drop.done\n";
    output << label_prefix << ".drop.body:\n";
    output << "  " << prefix << ".drop.element.addr = getelementptr " << field.llvm_type
           << ", ptr " << field_pointer_name << ", i64 0, i64 " << prefix << ".drop.index\n";
    output << "  call void @" << drop_symbol << "(ptr " << prefix << ".drop.element.addr)\n";
    output << "  store " << element_llvm_type_name << " zeroinitializer, ptr "
           << prefix << ".drop.element.addr\n";
    output << "  " << prefix << ".drop.next = add i64 " << prefix << ".drop.index, 1\n";
    output << "  br label %" << label_prefix << ".drop.walk\n";
    output << label_prefix << ".drop.done:\n";
    return output.str();
}

auto emit_fixed_array_dynamic_array_owned_cleanup_field_sequence(
    LoweredRecordLayout const& layout,
    LoweredRecordField const& field,
    DynamicArrayDescriptorCleanupPlan const& plan,
    std::string_view source_type_name,
    std::string_view length_value,
    std::optional<std::string> const& element_drop_symbol
) -> std::string {
    auto output = std::ostringstream {};
    auto field_pointer_name = "%" + std::string {source_type_name} + ".drop." + field.name + ".addr";
    auto prefix = "%" + std::string {source_type_name} + ".drop." + field.name;
    auto label_prefix = std::string {prefix};
    if (!label_prefix.empty() && label_prefix.front() == '%') {
        label_prefix.erase(label_prefix.begin());
    }

    output << "  " << field_pointer_name << " = getelementptr " << layout.llvm_type_name
           << ", ptr %value, i32 0, i32 " << field.index << "\n";
    output << "  br label %" << label_prefix << ".cleanup.entry\n";
    output << label_prefix << ".cleanup.entry:\n";
    output << "  br label %" << label_prefix << ".drop.walk\n";
    output << label_prefix << ".drop.walk:\n";
    output << "  " << prefix << ".drop.index = phi i64 [ 0, %" << label_prefix
           << ".cleanup.entry ], [ " << prefix << ".drop.next, %" << label_prefix
           << ".element.done ]\n";
    output << "  " << prefix << ".drop.more = icmp ult i64 " << prefix
           << ".drop.index, " << length_value << "\n";
    output << "  br i1 " << prefix << ".drop.more, label %" << label_prefix
           << ".drop.body, label %" << label_prefix << ".drop.done\n";
    output << label_prefix << ".drop.body:\n";
    output << "  " << prefix << ".drop.element.addr = getelementptr " << field.llvm_type
           << ", ptr " << field_pointer_name << ", i64 0, i64 " << prefix << ".drop.index\n";
    output << "  " << prefix << ".element.descriptor = load " << dynamic_array_descriptor_llvm_type()
           << ", ptr " << prefix << ".drop.element.addr\n";
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".element.cleanup.data",
        prefix + ".element.descriptor",
        DynamicArrayDescriptorField::data
    );
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".element.cleanup.length",
        prefix + ".element.descriptor",
        DynamicArrayDescriptorField::length
    );
    output << emit_dynamic_array_descriptor_field_projection(
        prefix + ".element.cleanup.capacity",
        prefix + ".element.descriptor",
        DynamicArrayDescriptorField::capacity
    );
    if (element_drop_symbol.has_value()) {
        output << "  br label %" << label_prefix << ".element.cleanup.entry\n";
        output << label_prefix << ".element.cleanup.entry:\n";
        output << "  br label %" << label_prefix << ".element.drop.walk\n";
        output << label_prefix << ".element.drop.walk:\n";
        output << "  " << prefix << ".element.drop.index = phi i64 [ 0, %" << label_prefix
               << ".element.cleanup.entry ], [ " << prefix << ".element.drop.next, %"
               << label_prefix << ".element.drop.body ]\n";
        output << "  " << prefix << ".element.drop.more = icmp ult i64 " << prefix
               << ".element.drop.index, " << prefix << ".element.cleanup.length\n";
        output << "  br i1 " << prefix << ".element.drop.more, label %" << label_prefix
               << ".element.drop.body, label %" << label_prefix << ".element.drop.done\n";
        output << label_prefix << ".element.drop.body:\n";
        output << emit_dynamic_array_element_address(
            plan,
            prefix + ".element.drop.element.addr",
            prefix + ".element.cleanup.data",
            prefix + ".element.drop.index"
        );
        output << "  call void @" << *element_drop_symbol << "(ptr "
               << prefix << ".element.drop.element.addr)\n";
        output << "  " << prefix << ".element.drop.next = add i64 "
               << prefix << ".element.drop.index, 1\n";
        output << "  br label %" << label_prefix << ".element.drop.walk\n";
        output << label_prefix << ".element.drop.done:\n";
    }
    output << "  call void @__orison_dynamic_array_deallocate(ptr " << prefix
           << ".element.cleanup.data, i64 " << plan.element_size_bytes << ", i64 "
           << prefix << ".element.cleanup.capacity)\n";
    output << emit_dynamic_array_descriptor_finalization(prefix + ".drop.element.addr");
    output << "  br label %" << label_prefix << ".element.done\n";
    output << label_prefix << ".element.done:\n";
    output << "  " << prefix << ".drop.next = add i64 " << prefix << ".drop.index, 1\n";
    output << "  br label %" << label_prefix << ".drop.walk\n";
    output << label_prefix << ".drop.done:\n";
    return output.str();
}

auto emit_owned_cleanup_value_at_pointer(
    std::string_view source_type_name,
    std::string_view llvm_type_name,
    std::string_view pointer_name,
    std::string_view name_prefix,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations,
    std::size_t depth
) -> std::optional<std::string>;

auto choice_payload_field_type(LoweredChoiceLayout const& layout) -> std::optional<std::string_view> {
    auto type = std::string_view {layout.llvm_type_name};
    if (type == "i32") {
        return std::nullopt;
    }
    if (!type.starts_with("{ i32, ") || !type.ends_with(" }")) {
        return std::nullopt;
    }
    return type.substr(7, type.size() - 9);
}

auto emit_choice_owned_cleanup_at_pointer(
    LoweredChoiceLayout const& choice,
    std::string_view pointer_name,
    std::string_view name_prefix,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations,
    std::size_t depth
) -> std::optional<std::string> {
    if (depth > 16) {
        return std::nullopt;
    }
    auto payload_field_type = choice_payload_field_type(choice);
    if (!payload_field_type.has_value()) {
        return std::string {};
    }

    auto output = std::ostringstream {};
    auto const prefix = std::string {name_prefix};
    auto label_prefix = prefix;
    if (!label_prefix.empty() && label_prefix.front() == '%') {
        label_prefix.erase(label_prefix.begin());
    }
    auto const choice_value = prefix + ".value";
    auto const tag_value = prefix + ".tag";
    output << "  " << choice_value << " = load " << choice.llvm_type_name
           << ", ptr " << pointer_name << "\n";
    output << "  " << tag_value << " = extractvalue " << choice.llvm_type_name
           << " " << choice_value << ", 0\n";

    for (auto const& variant : choice.variants) {
        auto payload_output = std::ostringstream {};
        auto const variant_prefix = prefix + "." + cleanup_local_name_part(variant.name);
        auto const payload_storage_pointer = variant_prefix + ".payload.addr";
        for (auto const& payload : variant.payloads) {
            auto payload_pointer = payload_storage_pointer;
            if (variant.payloads.size() != 1 || variant.lowered_payload_type != payload.llvm_type) {
                payload_pointer = variant_prefix + "." + cleanup_local_name_part(payload.name) + ".addr";
                payload_output << "  " << payload_pointer << " = getelementptr "
                               << variant.lowered_payload_type << ", ptr " << payload_storage_pointer
                               << ", i32 0, i32 " << payload.index << "\n";
            }
            auto cleanup = emit_owned_cleanup_value_at_pointer(
                payload.source_type_name,
                payload.llvm_type,
                payload_pointer,
                variant_prefix + "." + cleanup_local_name_part(payload.name),
                context,
                implementations,
                depth + 1
            );
            if (!cleanup.has_value()) {
                return std::nullopt;
            }
            payload_output << *cleanup;
        }
        if (payload_output.str().empty()) {
            continue;
        }

        auto const active_value = variant_prefix + ".is_active";
        auto const cleanup_block = label_prefix + "." + cleanup_local_name_part(variant.name) + ".cleanup";
        auto const after_block = label_prefix + "." + cleanup_local_name_part(variant.name) + ".after";
        output << "  " << active_value << " = icmp eq i32 " << tag_value
               << ", " << variant.tag << "\n";
        output << "  br i1 " << active_value << ", label %" << cleanup_block
               << ", label %" << after_block << "\n";
        output << cleanup_block << ":\n";
        output << "  " << payload_storage_pointer << " = getelementptr "
               << choice.llvm_type_name << ", ptr " << pointer_name << ", i32 0, i32 1\n";
        output << payload_output.str();
        output << "  br label %" << after_block << "\n";
        output << after_block << ":\n";
    }
    return output.str();
}

auto emit_owned_cleanup_value_at_pointer(
    std::string_view source_type_name,
    std::string_view llvm_type_name,
    std::string_view pointer_name,
    std::string_view name_prefix,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations,
    std::size_t depth
) -> std::optional<std::string> {
    if (depth > 16) {
        return std::nullopt;
    }
    if (auto plan = plan_dynamic_array_descriptor_cleanup(name_prefix, source_type_name, context)) {
        return emit_dynamic_array_owned_cleanup_field_sequence(
            *plan,
            pointer_name,
            name_prefix,
            owned_cleanup_element_symbol(plan->element_source_type_name, implementations)
        );
    }
    if (dynamic_array_element_source_type_name(source_type_name).has_value()) {
        return std::nullopt;
    }
    if (auto choice = context.choices.find(std::string {source_type_name});
        choice != context.choices.end()) {
        return emit_choice_owned_cleanup_at_pointer(
            choice->second,
            pointer_name,
            name_prefix,
            context,
            implementations,
            depth + 1
        );
    }
    if (context.records.contains(std::string {source_type_name})) {
        auto symbol = owned_cleanup_element_symbol(source_type_name, implementations);
        if (!symbol.has_value()) {
            return std::nullopt;
        }
        auto output = std::ostringstream {};
        output << "  call void @" << *symbol << "(ptr " << pointer_name << ")\n";
        output << "  store " << llvm_type_name << " zeroinitializer, ptr " << pointer_name << "\n";
        return output.str();
    }
    if (auto element_source_type = array_element_source_type_name(source_type_name)) {
        auto length = fixed_array_length_value(source_type_name);
        auto element_llvm_type = llvm_type_for_source_type_name(*element_source_type, context);
        auto symbol = owned_cleanup_element_symbol(*element_source_type, implementations);
        if (!length.has_value() || !element_llvm_type.has_value() || !symbol.has_value() ||
            !context.records.contains(*element_source_type)) {
            return std::nullopt;
        }
        auto output = std::ostringstream {};
        auto const prefix = std::string {name_prefix};
        auto label_prefix = prefix;
        if (!label_prefix.empty() && label_prefix.front() == '%') {
            label_prefix.erase(label_prefix.begin());
        }
        output << "  br label %" << label_prefix << ".cleanup.entry\n";
        output << label_prefix << ".cleanup.entry:\n";
        output << "  br label %" << label_prefix << ".drop.walk\n";
        output << label_prefix << ".drop.walk:\n";
        output << "  " << prefix << ".drop.index = phi i64 [ 0, %" << label_prefix
               << ".cleanup.entry ], [ " << prefix << ".drop.next, %" << label_prefix
               << ".drop.body ]\n";
        output << "  " << prefix << ".drop.more = icmp ult i64 " << prefix
               << ".drop.index, " << *length << "\n";
        output << "  br i1 " << prefix << ".drop.more, label %" << label_prefix
               << ".drop.body, label %" << label_prefix << ".drop.done\n";
        output << label_prefix << ".drop.body:\n";
        output << "  " << prefix << ".drop.element.addr = getelementptr " << llvm_type_name
               << ", ptr " << pointer_name << ", i64 0, i64 " << prefix << ".drop.index\n";
        output << "  call void @" << *symbol << "(ptr " << prefix << ".drop.element.addr)\n";
        output << "  store " << *element_llvm_type << " zeroinitializer, ptr "
               << prefix << ".drop.element.addr\n";
        output << "  " << prefix << ".drop.next = add i64 " << prefix << ".drop.index, 1\n";
        output << "  br label %" << label_prefix << ".drop.walk\n";
        output << label_prefix << ".drop.done:\n";
        return output.str();
    }
    return std::string {};
}

auto emit_record_owned_cleanup_body(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations
) -> std::string {
    auto layout = context.records.find(std::string {source_type_name});
    if (layout == context.records.end()) {
        return "  ret void\n";
    }

    auto output = std::ostringstream {};
    auto const cleanup_name = cleanup_local_name_part(source_type_name);
    for (auto const& field : layout->second.fields) {
        auto plan = plan_dynamic_array_descriptor_cleanup(
            std::string {source_type_name} + "." + field.name,
            field.source_type_name,
            context
        );
        if (plan.has_value()) {
            auto field_pointer_name = "%" + cleanup_name + ".drop." + field.name + ".addr";
            auto prefix = "%" + cleanup_name + ".drop." + field.name;
            output << "  " << field_pointer_name << " = getelementptr " << layout->second.llvm_type_name
                   << ", ptr %value, i32 0, i32 " << field.index << "\n";
            output << emit_dynamic_array_owned_cleanup_field_sequence(
                *plan,
                field_pointer_name,
                prefix,
                owned_cleanup_element_symbol(plan->element_source_type_name, implementations)
            );
            continue;
        }
        if (dynamic_array_element_source_type_name(field.source_type_name).has_value()) {
            continue;
        }
        if (context.choices.contains(field.source_type_name)) {
            auto field_pointer_name = "%" + cleanup_name + ".drop." + field.name + ".addr";
            output << "  " << field_pointer_name << " = getelementptr " << layout->second.llvm_type_name
                   << ", ptr %value, i32 0, i32 " << field.index << "\n";
            auto cleanup = emit_owned_cleanup_value_at_pointer(
                field.source_type_name,
                field.llvm_type,
                field_pointer_name,
                "%" + cleanup_name + ".drop." + field.name,
                context,
                implementations,
                0
            );
            if (cleanup.has_value()) {
                output << *cleanup;
                output << "  store " << field.llvm_type << " zeroinitializer, ptr "
                       << field_pointer_name << "\n";
            }
            continue;
        }
        auto drop_symbol = owned_cleanup_element_symbol(field.source_type_name, implementations);
        if (drop_symbol.has_value() && context.records.contains(field.source_type_name)) {
            output << emit_record_field_drop_sequence(
                layout->second,
                field,
                cleanup_name,
                *drop_symbol
            );
            continue;
        }

        auto element_source_type_name = array_element_source_type_name(field.source_type_name);
        auto length_value = fixed_array_length_value(field.source_type_name);
        if (!element_source_type_name.has_value() || !length_value.has_value()) {
            continue;
        }

        auto dynamic_array_element_plan = plan_dynamic_array_descriptor_cleanup(
            std::string {source_type_name} + "." + field.name + ".element",
            *element_source_type_name,
            context
        );
        if (dynamic_array_element_plan.has_value()) {
            output << emit_fixed_array_dynamic_array_owned_cleanup_field_sequence(
                layout->second,
                field,
                *dynamic_array_element_plan,
                cleanup_name,
                *length_value,
                owned_cleanup_element_symbol(dynamic_array_element_plan->element_source_type_name, implementations)
            );
            continue;
        }

        auto element_drop_symbol = owned_cleanup_element_symbol(*element_source_type_name, implementations);
        auto element_llvm_type_name = llvm_type_for_source_type_name(*element_source_type_name, context);
        if (!element_drop_symbol.has_value() || !element_llvm_type_name.has_value() ||
            !context.records.contains(*element_source_type_name)) {
            continue;
        }
        output << emit_fixed_array_record_drop_field_sequence(
            layout->second,
            field,
            cleanup_name,
            *element_llvm_type_name,
            *length_value,
            *element_drop_symbol
        );
    }
    output << "  ret void\n";
    return output.str();
}

auto emit_dynamic_array_owned_cleanup_body(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations
) -> std::optional<std::string> {
    auto plan = plan_dynamic_array_descriptor_cleanup(source_type_name, source_type_name, context);
    if (!plan.has_value()) {
        return std::nullopt;
    }

    auto output = std::ostringstream {};
    output << emit_dynamic_array_owned_cleanup_field_sequence(
        *plan,
        "%value",
        "%" + cleanup_local_name_part(source_type_name) + ".drop",
        owned_cleanup_element_symbol(plan->element_source_type_name, implementations)
    );
    output << "  ret void\n";
    return output.str();
}

auto emit_choice_owned_cleanup_body(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations
) -> std::string {
    auto layout = context.choices.find(std::string {source_type_name});
    if (layout == context.choices.end()) {
        return "  ret void\n";
    }
    auto cleanup = emit_owned_cleanup_value_at_pointer(
        source_type_name,
        layout->second.llvm_type_name,
        "%value",
        "%" + cleanup_local_name_part(source_type_name) + ".drop",
        context,
        implementations,
        0
    );
    if (!cleanup.has_value()) {
        return "  ret void\n";
    }
    auto output = std::ostringstream {};
    output << *cleanup;
    output << "  store " << layout->second.llvm_type_name << " zeroinitializer, ptr %value\n";
    output << "  ret void\n";
    return output.str();
}

auto owned_cleanup_type_requires_dynamic_array_deallocation(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::size_t depth = 0
) -> bool {
    if (depth > 16) {
        return false;
    }
    auto const alias = context.type_aliases.find(std::string {source_type_name});
    if (alias != context.type_aliases.end() && alias->second != source_type_name) {
        return owned_cleanup_type_requires_dynamic_array_deallocation(
            alias->second,
            context,
            depth + 1
        );
    }
    if (dynamic_array_element_source_type_name(source_type_name).has_value()) {
        return true;
    }
    if (auto element_source_type = array_element_source_type_name(source_type_name)) {
        return owned_cleanup_type_requires_dynamic_array_deallocation(
            *element_source_type,
            context,
            depth + 1
        );
    }
    auto const choice = context.choices.find(std::string {source_type_name});
    if (choice != context.choices.end()) {
        return std::ranges::any_of(
            choice->second.variants,
            [&](LoweredChoiceVariant const& variant) {
                return std::ranges::any_of(
                    variant.payloads,
                    [&](LoweredChoicePayload const& payload) {
                        return owned_cleanup_type_requires_dynamic_array_deallocation(
                            payload.source_type_name,
                            context,
                            depth + 1
                        );
                    }
                );
            }
        );
    }
    auto const record = context.records.find(std::string {source_type_name});
    if (record == context.records.end()) {
        return false;
    }
    return std::ranges::any_of(
        record->second.fields,
        [&](LoweredRecordField const& field) {
            return owned_cleanup_type_requires_dynamic_array_deallocation(
                field.source_type_name,
                context,
                depth + 1
            );
        }
    );
}

auto collect_owned_cleanup_definition_symbols(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations,
    std::vector<std::string> const& concurrency_result_cleanup_types,
    LlvmIrEmissionOptions const& options
) -> std::vector<std::string>;

auto collect_concurrency_result_cleanup_types(
    semantics::SemanticAnalysisResult const& semantic_result,
    LoweringContext const& context
) -> std::vector<std::string> {
    auto source_types = std::vector<std::string> {};
    for (auto const& summary : semantic_result.concurrency_expressions) {
        if ((!context.records.contains(summary.result_type_name) &&
             !context.choices.contains(summary.result_type_name)) ||
            !owned_cleanup_type_requires_dynamic_array_deallocation(
                summary.result_type_name,
                context
            ) ||
            std::ranges::find(source_types, summary.result_type_name) != source_types.end()) {
            continue;
        }
        source_types.push_back(summary.result_type_name);
    }
    return source_types;
}

auto recurrent_fixed_array_element_cleanup_types(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<std::string>;

auto module_declares_cleanup_type(
    syntax::ModuleSyntax const& module,
    std::string_view source_type_name
) -> bool {
    auto const generic_start = source_type_name.find('<');
    auto const base_name = source_type_name.substr(0, generic_start);
    return std::ranges::any_of(
               module.records,
               [&](syntax::RecordSyntax const& record) {
                   return record.name == base_name;
               }
           ) ||
        std::ranges::any_of(
               module.choices,
               [&](syntax::ChoiceSyntax const& choice) {
                   return choice.name == base_name;
               }
           );
}

void add_authorized_external_cleanup_implementations(
    syntax::ModuleSyntax const& module,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations,
    std::vector<semantics::OwnedCleanupImplementation>& implementations
) {
    for (auto const& authorization : authorizations) {
        if (!authorization.authorized || authorization.site.source_type_name.empty() ||
            authorization.site.abi_symbol_name.empty() ||
            module_declares_cleanup_type(module, authorization.site.source_type_name)) {
            continue;
        }
        auto const existing = std::ranges::find_if(
            implementations,
            [&](semantics::OwnedCleanupImplementation const& implementation) {
                return implementation.source_type_name == authorization.site.source_type_name &&
                    implementation.abi_symbol_name == authorization.site.abi_symbol_name;
            }
        );
        if (existing != implementations.end()) {
            continue;
        }
        implementations.push_back(semantics::OwnedCleanupImplementation {
            .source_type_name = authorization.site.source_type_name,
            .abi_symbol_name = authorization.site.abi_symbol_name,
            .proven = true,
            .origin = semantics::OwnedCleanupImplementationOrigin::compiler_intrinsic,
            .body = semantics::OwnedCleanupImplementationBodySummary {
                .finite = true,
            },
        });
    }
}

void add_compiler_intrinsic_cleanup_dependency(
    std::string_view source_type_name,
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation>& implementations,
    std::vector<std::string>& active_source_types
);

auto emit_owned_cleanup_definitions(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations,
    std::vector<OwnedCleanupDeclaration> const& owned_cleanup_declarations,
    std::vector<std::string> const& concurrency_result_cleanup_types,
    LlvmIrEmissionOptions const& options
) -> std::string {
    auto candidates = semantics::collect_semantic_owned_cleanup_implementation_candidates(module);
    auto implementations = semantics::collect_semantic_owned_cleanup_implementations(candidates);
    auto sites = std::vector<semantics::OwnedCleanupSite> {};
    sites.reserve(authorizations.size());
    for (auto const& authorization : authorizations) {
        sites.push_back(authorization.site);
    }
    for (auto const& declaration : owned_cleanup_declarations) {
        sites.push_back(semantics::OwnedCleanupSite {
            .source_type_name = declaration.source_type_name,
            .abi_symbol_name = declaration.symbol_name,
            .site_line = declaration.discovery_line,
        });
    }
    auto compiler_intrinsic_implementations =
        semantics::collect_compiler_intrinsic_owned_cleanup_implementations(sites, module);
    implementations.insert(
        implementations.end(),
        compiler_intrinsic_implementations.begin(),
        compiler_intrinsic_implementations.end()
    );
    add_authorized_external_cleanup_implementations(module, authorizations, implementations);
    auto active_source_types = std::vector<std::string> {};
    for (auto const& implementation : compiler_intrinsic_implementations) {
        add_compiler_intrinsic_cleanup_dependency(
            implementation.source_type_name,
            module,
            context,
            implementations,
            active_source_types
        );
    }
    for (auto const& source_type : concurrency_result_cleanup_types) {
        add_compiler_intrinsic_cleanup_dependency(
            source_type,
            module,
            context,
            implementations,
            active_source_types
        );
    }
    for (auto const& source_type : recurrent_fixed_array_element_cleanup_types(module, context)) {
        add_compiler_intrinsic_cleanup_dependency(
            source_type,
            module,
            context,
            implementations,
            active_source_types
        );
    }
    std::erase_if(
        implementations,
        [&](semantics::OwnedCleanupImplementation const& implementation) {
            return context.choices.contains(implementation.source_type_name) &&
                !owned_cleanup_type_requires_dynamic_array_deallocation(
                    implementation.source_type_name,
                    context
                );
        }
    );
    auto emitted_symbols = collect_owned_cleanup_definition_symbols(
        module,
        context,
        authorizations,
        concurrency_result_cleanup_types,
        options
    );
    for (auto const& declaration : owned_cleanup_declarations) {
        if (!declaration.emit_declaration) {
            continue;
        }
        auto const external_authorization = std::ranges::find_if(
            authorizations,
            [&](semantics::OwnedCleanupLoweringAuthorization const& authorization) {
                return authorization.authorized &&
                    authorization.site.source_type_name == declaration.source_type_name &&
                    authorization.site.abi_symbol_name == declaration.symbol_name &&
                    !module_declares_cleanup_type(module, declaration.source_type_name);
            }
        );
        if (external_authorization != authorizations.end()) {
            continue;
        }
        if (std::ranges::find(emitted_symbols, declaration.symbol_name) != emitted_symbols.end()) {
            continue;
        }
        emitted_symbols.push_back(declaration.symbol_name);
    }
    auto output = std::ostringstream {};
    for (auto const& symbol : emitted_symbols) {
        auto implementation = std::ranges::find_if(
            implementations,
            [&](semantics::OwnedCleanupImplementation const& candidate) {
                return candidate.abi_symbol_name == symbol;
            }
        );
        if (implementation == implementations.end()) {
            continue;
        }
        output << "define void @" << implementation->abi_symbol_name << "(ptr %value) {\n";
        output << "entry:\n";
        if (auto dynamic_array_body = emit_dynamic_array_owned_cleanup_body(
                implementation->source_type_name,
                context,
                implementations
            )) {
            output << *dynamic_array_body;
        } else if (context.choices.contains(implementation->source_type_name)) {
            output << emit_choice_owned_cleanup_body(
                implementation->source_type_name,
                context,
                implementations
            );
        } else {
            output << emit_record_owned_cleanup_body(
                implementation->source_type_name,
                context,
                implementations
            );
        }
        output << "}\n\n";
    }
    return output.str();
}

auto record_declaration_line(
    std::string_view source_type_name,
    syntax::ModuleSyntax const& module
) -> std::size_t {
    auto record = std::ranges::find_if(
        module.records,
        [&](syntax::RecordSyntax const& candidate) {
            return candidate.name == source_type_name;
        }
    );
    if (record == module.records.end()) {
        return 0;
    }
    return record->line;
}

auto choice_declaration_line(
    std::string_view source_type_name,
    syntax::ModuleSyntax const& module
) -> std::size_t {
    auto choice = std::ranges::find_if(
        module.choices,
        [&](syntax::ChoiceSyntax const& candidate) {
            return candidate.name == source_type_name;
        }
    );
    if (choice == module.choices.end()) {
        return 0;
    }
    return choice->line;
}

auto statement_contains_recur(syntax::StatementSyntax const& statement) -> bool {
    if (statement.kind == syntax::StatementKind::recur_statement) {
        return true;
    }
    if (std::ranges::any_of(statement.nested_statements, statement_contains_recur) ||
        std::ranges::any_of(statement.alternate_statements, statement_contains_recur)) {
        return true;
    }
    return std::ranges::any_of(statement.switch_cases, [](syntax::SwitchCaseSyntax const& switch_case) {
        return std::ranges::any_of(
            switch_case.statements,
            [](std::unique_ptr<syntax::StatementSyntax> const& nested) {
                return nested != nullptr && statement_contains_recur(*nested);
            }
        );
    });
}

auto recurrent_fixed_array_element_cleanup_types(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<std::string> {
    auto source_types = std::vector<std::string> {};
    auto collect_function = [&](syntax::FunctionSyntax const& function) {
        if (!std::ranges::any_of(function.body_statements, statement_contains_recur)) {
            return;
        }
        for (auto const& parameter : function.parameters) {
            auto element_source_type = array_element_source_type_name(
                render_source_type_name(parameter.type)
            );
            while (element_source_type.has_value()) {
                auto nested_element_source_type = array_element_source_type_name(
                    *element_source_type
                );
                if (!nested_element_source_type.has_value()) {
                    break;
                }
                element_source_type = std::move(nested_element_source_type);
            }
            if (!element_source_type.has_value() ||
                !context.records.contains(*element_source_type) ||
                std::ranges::find(source_types, *element_source_type) != source_types.end()) {
                continue;
            }
            source_types.push_back(std::move(*element_source_type));
        }
    };
    for (auto const& function : module.functions) {
        collect_function(function);
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            collect_function(method);
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            collect_function(method);
        }
    }
    return source_types;
}

void add_compiler_intrinsic_cleanup_dependency(
    std::string_view source_type_name,
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation>& implementations,
    std::vector<std::string>& active_source_types
) {
    auto const source_type = std::string {source_type_name};
    auto const record = context.records.find(source_type);
    auto const choice = context.choices.find(source_type);
    if (record == context.records.end() && choice == context.choices.end()) {
        return;
    }
    if (!module_declares_cleanup_type(module, source_type)) {
        return;
    }
    if (choice != context.choices.end() &&
        !owned_cleanup_type_requires_dynamic_array_deallocation(source_type, context)) {
        return;
    }
    if (std::ranges::find(active_source_types, source_type) != active_source_types.end()) {
        return;
    }

    if (record != context.records.end() || choice != context.choices.end()) {
        auto const symbol_name = semantics::owned_cleanup_abi_symbol_name(module.package_name, source_type);
        auto implementation = std::ranges::find_if(
            implementations,
            [&](semantics::OwnedCleanupImplementation const& candidate) {
                return candidate.source_type_name == source_type &&
                    candidate.abi_symbol_name == symbol_name;
            }
        );
        if (implementation == implementations.end()) {
            implementations.push_back(semantics::compiler_intrinsic_owned_cleanup_implementation(
                module.package_name,
                source_type,
                record != context.records.end()
                    ? record_declaration_line(source_type, module)
                    : choice_declaration_line(source_type, module)
            ));
        }
    }

    active_source_types.push_back(source_type);
    auto add_dependency = [&](std::string_view dependency_source_type) {
        if (auto element_source_type = dynamic_array_element_source_type_name(dependency_source_type)) {
            add_compiler_intrinsic_cleanup_dependency(
                *element_source_type,
                module,
                context,
                implementations,
                active_source_types
            );
            return;
        }
        if (auto element_source_type = array_element_source_type_name(dependency_source_type)) {
            add_compiler_intrinsic_cleanup_dependency(
                *element_source_type,
                module,
                context,
                implementations,
                active_source_types
            );
            return;
        }
        add_compiler_intrinsic_cleanup_dependency(
            dependency_source_type,
            module,
            context,
            implementations,
            active_source_types
        );
    };
    if (record != context.records.end()) {
        for (auto const& field : record->second.fields) {
            add_dependency(field.source_type_name);
        }
    } else {
        for (auto const& variant : choice->second.variants) {
            for (auto const& payload : variant.payloads) {
                add_dependency(payload.source_type_name);
            }
        }
    }
    active_source_types.pop_back();
}

auto owned_cleanup_implementation_for_type(
    std::string_view source_type_name,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations
) -> std::optional<semantics::OwnedCleanupImplementation> {
    auto implementation = std::ranges::find_if(
        implementations,
        [&](semantics::OwnedCleanupImplementation const& candidate) {
            return candidate.proven &&
                candidate.body.finite &&
                candidate.source_type_name == source_type_name;
        }
    );
    if (implementation == implementations.end()) {
        return std::nullopt;
    }
    return *implementation;
}

void add_owned_cleanup_definition_symbol_with_dependencies(
    std::string_view source_type_name,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupImplementation> const& implementations,
    std::vector<std::string>& symbols,
    std::vector<std::string>& active_source_types
) {
    auto const choice = context.choices.find(std::string {source_type_name});
    if (choice != context.choices.end()) {
        if (std::ranges::find(active_source_types, source_type_name) != active_source_types.end()) {
            return;
        }
        active_source_types.emplace_back(source_type_name);
        for (auto const& variant : choice->second.variants) {
            for (auto const& payload : variant.payloads) {
                auto dependency_source_type = std::string_view {payload.source_type_name};
                if (auto element_source_type = dynamic_array_element_source_type_name(dependency_source_type)) {
                    dependency_source_type = *element_source_type;
                } else if (auto element_source_type = array_element_source_type_name(dependency_source_type)) {
                    dependency_source_type = *element_source_type;
                }
                add_owned_cleanup_definition_symbol_with_dependencies(
                    dependency_source_type,
                    context,
                    implementations,
                    symbols,
                    active_source_types
                );
            }
        }
        active_source_types.pop_back();
        auto implementation = owned_cleanup_implementation_for_type(source_type_name, implementations);
        if (implementation.has_value() &&
            std::ranges::find(symbols, implementation->abi_symbol_name) == symbols.end()) {
            symbols.push_back(implementation->abi_symbol_name);
        }
        return;
    }
    auto implementation = owned_cleanup_implementation_for_type(source_type_name, implementations);
    if (!implementation.has_value()) {
        return;
    }
    if (std::ranges::find(symbols, implementation->abi_symbol_name) != symbols.end()) {
        return;
    }
    if (std::ranges::find(active_source_types, implementation->source_type_name) != active_source_types.end()) {
        return;
    }

    active_source_types.push_back(implementation->source_type_name);
    auto layout = context.records.find(implementation->source_type_name);
    if (layout != context.records.end()) {
        for (auto const& field : layout->second.fields) {
            if (auto element_source_type = dynamic_array_element_source_type_name(field.source_type_name)) {
                add_owned_cleanup_definition_symbol_with_dependencies(
                    *element_source_type,
                    context,
                    implementations,
                    symbols,
                    active_source_types
                );
                continue;
            }
            if (auto element_source_type = array_element_source_type_name(field.source_type_name)) {
                add_owned_cleanup_definition_symbol_with_dependencies(
                    *element_source_type,
                    context,
                    implementations,
                    symbols,
                    active_source_types
                );
                continue;
            }
            add_owned_cleanup_definition_symbol_with_dependencies(
                field.source_type_name,
                context,
                implementations,
                symbols,
                active_source_types
            );
        }
    }

    active_source_types.pop_back();
    symbols.push_back(implementation->abi_symbol_name);
}

auto collect_direct_owned_cleanup_definition_types(
    std::vector<semantics::OwnedCleanupImplementation> const& implementations,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations,
    LlvmIrEmissionOptions const& options
) -> std::vector<std::string> {
    auto source_types = std::vector<std::string> {};
    for (auto const& implementation : implementations) {
        if (!has_authorized_owned_cleanup_definition(implementation, authorizations) &&
            !has_runtime_indexed_cleanup_owned_cleanup_definition(implementation, options)) {
            continue;
        }
        if (std::ranges::find(source_types, implementation.source_type_name) != source_types.end()) {
            continue;
        }
        source_types.push_back(implementation.source_type_name);
    }
    return source_types;
}

auto collect_owned_cleanup_definition_symbols(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations,
    std::vector<std::string> const& concurrency_result_cleanup_types,
    LlvmIrEmissionOptions const& options
) -> std::vector<std::string> {
    auto candidates = semantics::collect_semantic_owned_cleanup_implementation_candidates(module);
    auto implementations = semantics::collect_semantic_owned_cleanup_implementations(candidates);
    auto sites = std::vector<semantics::OwnedCleanupSite> {};
    sites.reserve(authorizations.size());
    for (auto const& authorization : authorizations) {
        sites.push_back(authorization.site);
    }
    auto compiler_intrinsic_implementations =
        semantics::collect_compiler_intrinsic_owned_cleanup_implementations(sites, module);
    implementations.insert(
        implementations.end(),
        compiler_intrinsic_implementations.begin(),
        compiler_intrinsic_implementations.end()
    );
    auto active_source_types = std::vector<std::string> {};
    for (auto const& implementation : compiler_intrinsic_implementations) {
        add_compiler_intrinsic_cleanup_dependency(
            implementation.source_type_name,
            module,
            context,
            implementations,
            active_source_types
        );
    }
    for (auto const& source_type : concurrency_result_cleanup_types) {
        add_compiler_intrinsic_cleanup_dependency(
            source_type,
            module,
            context,
            implementations,
            active_source_types
        );
    }
    auto recurrent_fixed_array_element_types =
        recurrent_fixed_array_element_cleanup_types(module, context);
    for (auto const& source_type : recurrent_fixed_array_element_types) {
        add_compiler_intrinsic_cleanup_dependency(
            source_type,
            module,
            context,
            implementations,
            active_source_types
        );
    }
    std::erase_if(
        implementations,
        [&](semantics::OwnedCleanupImplementation const& implementation) {
            return context.choices.contains(implementation.source_type_name) &&
                !owned_cleanup_type_requires_dynamic_array_deallocation(
                    implementation.source_type_name,
                    context
                );
        }
    );
    auto symbols = std::vector<std::string> {};
    active_source_types.clear();
    auto direct_source_types = collect_direct_owned_cleanup_definition_types(
        implementations,
        authorizations,
        options
    );
    for (auto const& source_type : recurrent_fixed_array_element_types) {
        if (std::ranges::find(direct_source_types, source_type) == direct_source_types.end()) {
            direct_source_types.push_back(source_type);
        }
    }
    for (auto const& source_type : concurrency_result_cleanup_types) {
        if (std::ranges::find(direct_source_types, source_type) == direct_source_types.end()) {
            direct_source_types.push_back(source_type);
        }
    }
    for (auto const& source_type : direct_source_types) {
        add_owned_cleanup_definition_symbol_with_dependencies(
            source_type,
            context,
            implementations,
            symbols,
            active_source_types
        );
    }
    return symbols;
}

auto collect_direct_owned_cleanup_definition_symbols(
    syntax::ModuleSyntax const& module
) -> std::vector<std::string> {
    auto candidates = semantics::collect_semantic_owned_cleanup_implementation_candidates(module);
    auto implementations = semantics::collect_semantic_owned_cleanup_implementations(candidates);
    auto symbols = std::vector<std::string> {};
    for (auto const& implementation : implementations) {
        if (implementation.origin != semantics::OwnedCleanupImplementationOrigin::semantic_candidate ||
            !implementation.proven ||
            !implementation.body.finite) {
            continue;
        }
        if (std::ranges::find(symbols, implementation.abi_symbol_name) != symbols.end()) {
            continue;
        }
        symbols.push_back(implementation.abi_symbol_name);
    }
    return symbols;
}

auto collect_runtime_indexed_member_cleanup_sibling_fields(
    LoweringContext const& context,
    std::vector<RuntimeIndexedMemberCleanupFunctionRewriteEditScriptPlan> const& edit_script_plans,
    std::vector<std::string> const& owned_cleanup_symbols,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations
) -> std::vector<RuntimeIndexedMemberCleanupSiblingField> {
    auto fields = std::vector<RuntimeIndexedMemberCleanupSiblingField> {};
    for (auto const& plan : edit_script_plans) {
        if (plan.element_source_type_name.empty() || plan.moved_member_path.empty()) {
            continue;
        }
        auto const record = context.records.find(plan.element_source_type_name);
        if (record == context.records.end()) {
            continue;
        }

        auto plan_fields = std::vector<RuntimeIndexedMemberCleanupSiblingField> {};
        auto const* current_record = &record->second;
        auto field_path_prefix = std::vector<std::string> {};
        auto field_index_prefix = std::vector<std::size_t> {};
        auto container_type_prefix = std::vector<std::string> {};
        auto path_resolved = true;
        for (auto depth = std::size_t {0}; depth < plan.moved_member_path.size(); ++depth) {
            auto const& selected_field_name = plan.moved_member_path[depth];
            auto const selected_field = std::ranges::find_if(
                current_record->fields,
                [&](LoweredRecordField const& field) {
                    return field.name == selected_field_name;
                }
            );
            if (selected_field == current_record->fields.end()) {
                path_resolved = false;
                break;
            }

            auto container_type_names = container_type_prefix;
            container_type_names.push_back(current_record->llvm_type_name);
            for (auto const& field : current_record->fields) {
                if (field.name == selected_field_name || field.source_type_name.empty() || field.llvm_type.empty()) {
                    continue;
                }
                auto owned_cleanup_symbol_name = semantics::owned_cleanup_abi_symbol_name(
                    context.package_name,
                    field.source_type_name
                );
                auto owned_cleanup_definition_available =
                    std::ranges::find(owned_cleanup_symbols, owned_cleanup_symbol_name) !=
                    owned_cleanup_symbols.end();
                if (!owned_cleanup_definition_available) {
                    auto const authorization = std::ranges::find_if(
                        authorizations,
                        [&](semantics::OwnedCleanupLoweringAuthorization const& candidate) {
                            return candidate.authorized &&
                                candidate.site.source_type_name == field.source_type_name &&
                                !candidate.site.abi_symbol_name.empty();
                        }
                    );
                    if (authorization != authorizations.end()) {
                        owned_cleanup_symbol_name = authorization->site.abi_symbol_name;
                        owned_cleanup_definition_available = true;
                    }
                }

                auto dynamic_array_cleanup_plan = plan_dynamic_array_descriptor_cleanup(
                    plan.owner_name + ".member_cleanup." + field.name,
                    field.source_type_name,
                    context
                );
                auto dynamic_array_element_owned_cleanup_symbol_name = std::string {};
                auto dynamic_array_cleanup_available = false;
                if (dynamic_array_cleanup_plan.has_value()) {
                    dynamic_array_cleanup_available = is_scalar_or_nonowning_source_type(
                        dynamic_array_cleanup_plan->element_source_type_name
                    );
                    if (!dynamic_array_cleanup_available) {
                        auto const expected_element_symbol = semantics::owned_cleanup_abi_symbol_name(
                            context.package_name,
                            dynamic_array_cleanup_plan->element_source_type_name
                        );
                        if (std::ranges::find(owned_cleanup_symbols, expected_element_symbol) !=
                            owned_cleanup_symbols.end()) {
                            dynamic_array_element_owned_cleanup_symbol_name = expected_element_symbol;
                            dynamic_array_cleanup_available = true;
                        } else {
                            auto const element_authorization = std::ranges::find_if(
                                authorizations,
                                [&](semantics::OwnedCleanupLoweringAuthorization const& candidate) {
                                    return candidate.authorized &&
                                        candidate.site.source_type_name ==
                                            dynamic_array_cleanup_plan->element_source_type_name &&
                                        !candidate.site.abi_symbol_name.empty();
                                }
                            );
                            if (element_authorization != authorizations.end()) {
                                dynamic_array_element_owned_cleanup_symbol_name =
                                    element_authorization->site.abi_symbol_name;
                                dynamic_array_cleanup_available = true;
                            }
                        }
                    }
                }

                auto field_path = field_path_prefix;
                field_path.push_back(field.name);
                auto field_indices = field_index_prefix;
                field_indices.push_back(field.index);
                plan_fields.push_back(RuntimeIndexedMemberCleanupSiblingField {
                    .owner_name = plan.owner_name,
                    .index_expression_text = plan.index_expression_text,
                    .element_source_type_name = plan.element_source_type_name,
                    .moved_source_type_name = plan.moved_source_type_name,
                    .moved_member_path = plan.moved_member_path,
                    .field_path = std::move(field_path),
                    .field_indices = std::move(field_indices),
                    .container_llvm_type_names = container_type_names,
                    .field_name = field.name,
                    .field_source_type_name = field.source_type_name,
                    .field_llvm_type_name = field.llvm_type,
                    .owned_cleanup_symbol_name = std::move(owned_cleanup_symbol_name),
                    .field_index = field.index,
                    .owned_cleanup_definition_available = owned_cleanup_definition_available,
                    .inline_dynamic_array_cleanup = dynamic_array_cleanup_plan.has_value(),
                    .dynamic_array_element_source_type_name = dynamic_array_cleanup_plan.has_value()
                        ? dynamic_array_cleanup_plan->element_source_type_name
                        : "",
                    .dynamic_array_element_llvm_type_name = dynamic_array_cleanup_plan.has_value()
                        ? dynamic_array_cleanup_plan->element_llvm_type
                        : "",
                    .dynamic_array_element_size_bytes = dynamic_array_cleanup_plan.has_value()
                        ? dynamic_array_cleanup_plan->element_size_bytes
                        : 0,
                    .dynamic_array_element_owned_cleanup_symbol_name =
                        std::move(dynamic_array_element_owned_cleanup_symbol_name),
                    .dynamic_array_cleanup_available = dynamic_array_cleanup_available,
                });
            }

            if (depth + 1 == plan.moved_member_path.size()) {
                break;
            }
            if (selected_field->source_type_name.empty()) {
                path_resolved = false;
                break;
            }
            auto const nested_record = context.records.find(selected_field->source_type_name);
            if (nested_record == context.records.end()) {
                path_resolved = false;
                break;
            }
            field_path_prefix.push_back(selected_field->name);
            field_index_prefix.push_back(selected_field->index);
            container_type_prefix.push_back(current_record->llvm_type_name);
            current_record = &nested_record->second;
        }
        if (path_resolved) {
            fields.insert(
                fields.end(),
                std::make_move_iterator(plan_fields.begin()),
                std::make_move_iterator(plan_fields.end())
            );
        }
    }
    return fields;
}

auto collect_runtime_indexed_member_cleanup_helper_owned_cleanup_bindings(
    std::vector<RuntimeIndexedMemberCleanupFunctionRewriteEditScriptPlan> const& edit_script_plans,
    std::vector<RuntimeIndexedMemberCleanupSiblingField> const& sibling_fields
) -> std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> {
    auto bindings = std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> {};
    for (auto const& plan : edit_script_plans) {
        if (plan.member_cleanup_target_symbol_name.empty() ||
            plan.element_source_type_name.empty() ||
            plan.moved_member_path.empty()) {
            continue;
        }

        auto matching_fields = std::vector<RuntimeIndexedMemberCleanupSiblingField const*> {};
        for (auto const& field : sibling_fields) {
            if (field.owner_name == plan.owner_name &&
                field.index_expression_text == plan.index_expression_text &&
                field.element_source_type_name == plan.element_source_type_name &&
                field.moved_source_type_name == plan.moved_source_type_name &&
                field.moved_member_path == plan.moved_member_path) {
                matching_fields.push_back(&field);
            }
        }

        auto const all_owned_cleanup_definitions_available = std::ranges::all_of(
            matching_fields,
            [](RuntimeIndexedMemberCleanupSiblingField const* field) {
                return field != nullptr &&
                    ((field->inline_dynamic_array_cleanup && field->dynamic_array_cleanup_available) ||
                     (field->owned_cleanup_definition_available &&
                      !field->owned_cleanup_symbol_name.empty())) &&
                    !field->field_llvm_type_name.empty();
            }
        );
        auto const helper_definition_ready =
            all_owned_cleanup_definitions_available &&
            std::ranges::all_of(
                matching_fields,
                [](RuntimeIndexedMemberCleanupSiblingField const* field) {
                    return field != nullptr &&
                        !field->field_path.empty() &&
                        field->field_indices.size() == field->field_path.size() &&
                        field->container_llvm_type_names.size() == field->field_path.size();
                }
            );

        bindings.push_back(RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings {
            .owner_name = plan.owner_name,
            .index_expression_text = plan.index_expression_text,
            .element_source_type_name = plan.element_source_type_name,
            .moved_source_type_name = plan.moved_source_type_name,
            .moved_member_path = plan.moved_member_path,
            .helper_symbol_name = plan.member_cleanup_target_symbol_name,
            .sibling_binding_count = matching_fields.size(),
            .all_owned_cleanup_definitions_available = all_owned_cleanup_definitions_available,
            .nested_member_path = plan.moved_member_path.size() > 1,
            .helper_definition_ready = helper_definition_ready,
            .production_enabled = helper_definition_ready,
            .source_line = plan.source_line,
        });
    }
    return bindings;
}

auto collect_runtime_indexed_member_cleanup_helper_bodies(
    std::vector<RuntimeIndexedMemberCleanupFunctionRewriteEditScriptPlan> const& edit_script_plans,
    std::vector<RuntimeIndexedMemberCleanupSiblingField> const& sibling_fields
) -> std::vector<RuntimeIndexedMemberCleanupHelperBody> {
    auto bodies = std::vector<RuntimeIndexedMemberCleanupHelperBody> {};
    for (auto const& plan : edit_script_plans) {
        if (plan.member_cleanup_target_symbol_name.empty() ||
            plan.element_source_type_name.empty() ||
            plan.moved_member_path.empty()) {
            continue;
        }

        auto operations = std::vector<RuntimeIndexedMemberCleanupHelperBodyOperation> {};
        for (auto const& field : sibling_fields) {
            if (field.owner_name != plan.owner_name ||
                field.index_expression_text != plan.index_expression_text ||
                field.element_source_type_name != plan.element_source_type_name ||
                field.moved_source_type_name != plan.moved_source_type_name ||
                field.moved_member_path != plan.moved_member_path) {
                continue;
            }
            auto const address_projection_ready =
                !field.field_path.empty() &&
                field.field_indices.size() == field.field_path.size() &&
                field.container_llvm_type_names.size() == field.field_path.size();
            auto const owned_cleanup_call_ready = field.inline_dynamic_array_cleanup
                ? field.dynamic_array_cleanup_available
                : field.owned_cleanup_definition_available &&
                    !field.owned_cleanup_symbol_name.empty();
            operations.push_back(RuntimeIndexedMemberCleanupHelperBodyOperation {
                .field_path = field.field_path,
                .field_indices = field.field_indices,
                .container_llvm_type_names = field.container_llvm_type_names,
                .field_llvm_type_name = field.field_llvm_type_name,
                .owned_cleanup_symbol_name = field.owned_cleanup_symbol_name,
                .address_projection_ready = address_projection_ready,
                .owned_cleanup_call_ready = owned_cleanup_call_ready,
                .zero_store_ready = !field.field_llvm_type_name.empty(),
                .inline_dynamic_array_cleanup = field.inline_dynamic_array_cleanup,
                .dynamic_array_element_source_type_name =
                    field.dynamic_array_element_source_type_name,
                .dynamic_array_element_llvm_type_name =
                    field.dynamic_array_element_llvm_type_name,
                .dynamic_array_element_size_bytes = field.dynamic_array_element_size_bytes,
                .dynamic_array_element_owned_cleanup_symbol_name =
                    field.dynamic_array_element_owned_cleanup_symbol_name,
            });
        }

        auto const helper_definition_ready = std::ranges::all_of(
            operations,
            [](RuntimeIndexedMemberCleanupHelperBodyOperation const& operation) {
                return operation.address_projection_ready &&
                    operation.owned_cleanup_call_ready &&
                    operation.zero_store_ready;
            }
        );
        bodies.push_back(RuntimeIndexedMemberCleanupHelperBody {
            .owner_name = plan.owner_name,
            .index_expression_text = plan.index_expression_text,
            .element_source_type_name = plan.element_source_type_name,
            .moved_source_type_name = plan.moved_source_type_name,
            .moved_member_path = plan.moved_member_path,
            .helper_symbol_name = plan.member_cleanup_target_symbol_name,
            .operations = std::move(operations),
            .nested_member_path = plan.moved_member_path.size() > 1,
            .helper_definition_ready = helper_definition_ready,
            .production_enabled = helper_definition_ready,
            .source_line = plan.source_line,
        });
    }
    return bodies;
}

auto helper_owned_cleanup_bindings_ready_for(
    RuntimeIndexedMemberCleanupProductionReadiness const& readiness,
    std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> const& helper_owned_cleanup_bindings
) -> bool {
    if (readiness.moved_member_path.empty()) {
        return true;
    }
    auto matched = false;
    auto ready = true;
    for (auto const& bindings : helper_owned_cleanup_bindings) {
        if (bindings.owner_name != readiness.owner_name ||
            bindings.index_expression_text != readiness.index_expression_text ||
            bindings.element_source_type_name != readiness.element_source_type_name ||
            bindings.moved_source_type_name != readiness.moved_source_type_name ||
            bindings.moved_member_path != readiness.moved_member_path) {
            continue;
        }
        matched = true;
        ready = ready &&
            bindings.helper_definition_ready &&
            bindings.all_owned_cleanup_definitions_available &&
            !bindings.helper_symbol_name.empty();
    }
    return matched && ready;
}

auto member_cleanup_path_text(std::vector<std::string> const& path) -> std::string {
    if (path.empty()) {
        return "none";
    }
    auto text = std::ostringstream {};
    for (auto index = std::size_t {0}; index < path.size(); ++index) {
        if (index > 0) {
            text << ".";
        }
        text << path[index];
    }
    return text.str();
}

template <typename Record>
auto member_cleanup_site_fragment(Record const& record) -> std::string {
    auto text = std::ostringstream {};
    text << "owner " << record.owner_name
         << " index " << record.index_expression_text
         << " element " << record.element_source_type_name
         << " moved " << record.moved_source_type_name
         << " member-path " << member_cleanup_path_text(record.moved_member_path);
    return text.str();
}

template <typename Record>
auto helper_owned_cleanup_bindings_ready_for(
    Record const& record,
    std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> const& helper_owned_cleanup_bindings
) -> bool {
    return helper_owned_cleanup_bindings_ready_for(
        RuntimeIndexedMemberCleanupProductionReadiness {
            .owner_name = record.owner_name,
            .index_expression_text = record.index_expression_text,
            .element_source_type_name = record.element_source_type_name,
            .moved_source_type_name = record.moved_source_type_name,
            .moved_member_path = record.moved_member_path,
        },
        helper_owned_cleanup_bindings
    );
}

template <typename Record>
auto remove_helper_drop_binding_blocker_if_ready(
    Record& record,
    std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> const& helper_owned_cleanup_bindings
) -> bool {
    if (!helper_owned_cleanup_bindings_ready_for(record, helper_owned_cleanup_bindings)) {
        return false;
    }
    auto const old_size = record.blockers.size();
    std::erase(record.blockers, "member-helper-drop-bindings");
    return record.blockers.size() != old_size;
}

template <typename Record>
void replace_runtime_indexed_member_cleanup_audit_line(
    std::vector<std::string>& audit_lines,
    std::string_view report_prefix,
    Record const& record,
    std::string replacement
) {
    auto const site_fragment = member_cleanup_site_fragment(record);
    auto line = std::ranges::find_if(
        audit_lines,
        [&](std::string const& candidate) {
            return candidate.starts_with(report_prefix) &&
                candidate.find(site_fragment) != std::string::npos;
        }
    );
    if (line != audit_lines.end()) {
        *line = std::move(replacement);
    }
}

template <typename Record>
void erase_runtime_indexed_member_cleanup_audit_lines(
    std::vector<std::string>& audit_lines,
    std::string_view report_prefix,
    Record const& record
) {
    auto const site_fragment = member_cleanup_site_fragment(record);
    std::erase_if(
        audit_lines,
        [&](std::string const& candidate) {
            return candidate.starts_with(report_prefix) &&
                candidate.find(site_fragment) != std::string::npos;
        }
    );
}

template <typename Record, typename Report>
void refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
    std::vector<Record>& records,
    std::vector<std::string>& audit_lines,
    std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> const& helper_owned_cleanup_bindings,
    std::string_view report_prefix,
    Report report
) {
    for (auto& record : records) {
        if (remove_helper_drop_binding_blocker_if_ready(record, helper_owned_cleanup_bindings)) {
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                report_prefix,
                record,
                report(record)
            );
        }
    }
}

void refresh_runtime_indexed_member_cleanup_production_readiness_with_helper_bindings(
    std::vector<RuntimeIndexedMemberCleanupProductionReadiness>& readiness,
    std::vector<std::string>& audit_lines,
    std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> const& helper_owned_cleanup_bindings
) {
    for (auto& entry : readiness) {
        entry.helper_owned_cleanup_bindings_ready =
            helper_owned_cleanup_bindings_ready_for(entry, helper_owned_cleanup_bindings);
        auto const helper_blocker = std::string {"member-helper-drop-bindings"};
        auto const blocker_position = std::ranges::find(entry.blockers, helper_blocker);
        if (entry.helper_owned_cleanup_bindings_ready) {
            if (blocker_position != entry.blockers.end()) {
                entry.blockers.erase(blocker_position);
            }
        } else if (blocker_position == entry.blockers.end()) {
            entry.blockers.push_back(helper_blocker);
        }
        entry.production_gate_ready =
            entry.proof_ready &&
            entry.target_metadata_ready &&
            entry.helper_owned_cleanup_bindings_ready &&
            entry.cfg_slice_ready &&
            entry.module_mutation_ready &&
            entry.production_member_cleanup_ready;
        entry.production_ready = entry.production_gate_ready && entry.production_enabled;
        replace_runtime_indexed_member_cleanup_audit_line(
            audit_lines,
            "runtime-index member cleanup production-readiness",
            entry,
            runtime_indexed_member_cleanup_production_readiness_report(entry)
        );
    }
}

void refresh_runtime_indexed_member_cleanup_promotion_checklists(
    std::vector<RuntimeIndexedMemberCleanupFunctionRewriteEditScriptValidation>& validations,
    std::vector<RuntimeIndexedMemberCleanupFunctionRewriteStagedApplyPlan>& staged_apply_plans,
    std::vector<RuntimeIndexedMemberCleanupModuleMutationGate>& module_mutation_gates,
    std::vector<RuntimeIndexedMemberCleanupPromotionChecklist>& checklists,
    std::vector<RuntimeIndexedMemberCleanupPromotionSeam>& seams,
    std::vector<RuntimeIndexedMemberCleanupProductionReadiness> const& readiness,
    std::vector<std::string>& audit_lines
) {
    for (auto const& production : readiness) {
        if (!production.production_ready) {
            continue;
        }
        auto validation = std::ranges::find_if(
            validations,
            [&](RuntimeIndexedMemberCleanupFunctionRewriteEditScriptValidation const& candidate) {
                return production.owner_name == candidate.owner_name &&
                    production.index_expression_text == candidate.index_expression_text &&
                    production.element_source_type_name == candidate.element_source_type_name &&
                    production.moved_source_type_name == candidate.moved_source_type_name &&
                    production.moved_member_path == candidate.moved_member_path;
            }
        );
        if (validation != validations.end()) {
            std::erase(validation->blockers, "production-member-cleanup-module-mutation");
            validation->report_only = !validation->validation_ready;
            validation->production_enabled = validation->validation_ready;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup function-rewrite-edit-script-validation",
                *validation,
                runtime_indexed_member_cleanup_function_rewrite_edit_script_validation_report(*validation)
            );
        }
        auto staged_apply = std::ranges::find_if(
            staged_apply_plans,
            [&](RuntimeIndexedMemberCleanupFunctionRewriteStagedApplyPlan const& candidate) {
                return production.owner_name == candidate.owner_name &&
                    production.index_expression_text == candidate.index_expression_text &&
                    production.element_source_type_name == candidate.element_source_type_name &&
                    production.moved_source_type_name == candidate.moved_source_type_name &&
                    production.moved_member_path == candidate.moved_member_path;
            }
        );
        if (staged_apply != staged_apply_plans.end()) {
            std::erase(staged_apply->blockers, "production-member-cleanup-module-mutation");
            staged_apply->branch_replacement_applied = staged_apply->branch_replacement_planned;
            staged_apply->cleanup_cfg_appended = staged_apply->cleanup_cfg_append_planned;
            staged_apply->phi_retarget_applied = staged_apply->phi_retarget_planned;
            staged_apply->report_only = !staged_apply->staged_apply_ready;
            staged_apply->production_enabled = staged_apply->staged_apply_ready;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup function-rewrite-staged-apply-plan",
                *staged_apply,
                runtime_indexed_member_cleanup_function_rewrite_staged_apply_plan_report(*staged_apply)
            );
        }
        auto module_gate = std::ranges::find_if(
            module_mutation_gates,
            [&](RuntimeIndexedMemberCleanupModuleMutationGate const& candidate) {
                return production.owner_name == candidate.owner_name &&
                    production.index_expression_text == candidate.index_expression_text &&
                    production.element_source_type_name == candidate.element_source_type_name &&
                    production.moved_source_type_name == candidate.moved_source_type_name &&
                    production.moved_member_path == candidate.moved_member_path;
            }
        );
        if (module_gate != module_mutation_gates.end()) {
            std::erase(module_gate->blockers, "member-cleanup-module-mutation");
            std::erase(module_gate->blockers, "production-member-cleanup");
            module_gate->module_mutation_enabled = true;
            module_gate->production_member_cleanup_enabled = true;
            module_gate->prerequisites_met =
                module_gate->cfg_slice_ready &&
                module_gate->edit_script_validation_ready &&
                module_gate->staged_apply_ready;
            module_gate->production_enabled = module_gate->prerequisites_met;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup module-mutation-gate",
                *module_gate,
                runtime_indexed_member_cleanup_module_mutation_gate_report(*module_gate)
            );
        }
    }
    for (auto& checklist : checklists) {
        auto const matched_readiness = std::ranges::find_if(
            readiness,
            [&](RuntimeIndexedMemberCleanupProductionReadiness const& entry) {
                return checklist.owner_name == entry.owner_name &&
                    checklist.index_expression_text == entry.index_expression_text &&
                    checklist.element_source_type_name == entry.element_source_type_name &&
                    checklist.moved_source_type_name == entry.moved_source_type_name &&
                    checklist.moved_member_path == entry.moved_member_path;
            }
        );
        if (matched_readiness == readiness.end() || !matched_readiness->production_ready) {
            continue;
        }
        checklist.module_mutation_ready = matched_readiness->module_mutation_ready;
        checklist.production_readiness_ready = matched_readiness->production_ready;
        std::erase(checklist.blockers, "member-helper-drop-bindings");
        std::erase(checklist.blockers, "member-cleanup-module-mutation");
        std::erase(checklist.blockers, "production-member-cleanup");
        checklist.promotion_ready =
            checklist.rewrite_candidate_ready &&
            checklist.edit_script_ready &&
            checklist.validation_ready &&
            checklist.staged_apply_ready &&
            checklist.module_mutation_ready &&
            checklist.production_readiness_ready &&
            checklist.blockers.empty();
        checklist.report_only = !checklist.promotion_ready;
        checklist.production_enabled = checklist.promotion_ready;
        replace_runtime_indexed_member_cleanup_audit_line(
            audit_lines,
            "runtime-index member cleanup promotion-checklist",
            checklist,
            runtime_indexed_member_cleanup_promotion_checklist_report(checklist)
        );
        if (checklist.promotion_ready) {
            erase_runtime_indexed_member_cleanup_audit_lines(
                audit_lines,
                "runtime-index member cleanup production blocker",
                checklist
            );
            erase_runtime_indexed_member_cleanup_audit_lines(
                audit_lines,
                "runtime-index member cleanup edit-script validation diagnostic",
                checklist
            );
            erase_runtime_indexed_member_cleanup_audit_lines(
                audit_lines,
                "runtime-index member cleanup staged-apply diagnostic",
                checklist
            );
            erase_runtime_indexed_member_cleanup_audit_lines(
                audit_lines,
                "runtime-index member cleanup module-mutation diagnostic",
                checklist
            );
            erase_runtime_indexed_member_cleanup_audit_lines(
                audit_lines,
                "runtime-index member cleanup mutation production blocker",
                checklist
            );
        }
    }
    for (auto& seam : seams) {
        auto const checklist = std::ranges::find_if(
            checklists,
            [&](RuntimeIndexedMemberCleanupPromotionChecklist const& candidate) {
                return seam.owner_name == candidate.owner_name &&
                    seam.index_expression_text == candidate.index_expression_text &&
                    seam.element_source_type_name == candidate.element_source_type_name &&
                    seam.moved_source_type_name == candidate.moved_source_type_name &&
                    seam.moved_member_path == candidate.moved_member_path;
            }
        );
        if (checklist == checklists.end() || !checklist->promotion_ready) {
            continue;
        }
        std::erase(seam.blockers, "member-helper-drop-bindings");
        seam.checklist_ready = true;
        seam.mutation_seam_selected = true;
        seam.promotion_ready = seam.ir_mutation_enabled &&
            seam.production_gate_enabled &&
            seam.blockers.empty();
        seam.report_only = !seam.promotion_ready;
        seam.production_enabled = seam.promotion_ready;
        replace_runtime_indexed_member_cleanup_audit_line(
            audit_lines,
            "runtime-index member cleanup promotion-seam",
            seam,
            runtime_indexed_member_cleanup_promotion_seam_report(seam)
        );
    }
}

template <typename LeftRecord, typename RightRecord>
auto same_runtime_indexed_member_cleanup_refresh_key(
    LeftRecord const& left,
    RightRecord const& right
) -> bool {
    return left.owner_name == right.owner_name &&
        left.index_expression_text == right.index_expression_text &&
        left.element_source_type_name == right.element_source_type_name &&
        left.moved_source_type_name == right.moved_source_type_name &&
        left.moved_member_path == right.moved_member_path;
}

template <typename KeyRecord, typename Record>
auto find_runtime_indexed_member_cleanup_refresh_record(
    KeyRecord const& key_record,
    std::vector<Record> const& records
) -> Record const* {
    auto const found = std::ranges::find_if(
        records,
        [&](Record const& record) {
            return same_runtime_indexed_member_cleanup_refresh_key(key_record, record);
        }
    );
    if (found == records.end()) {
        return nullptr;
    }
    return &*found;
}

void refresh_runtime_indexed_member_cleanup_mutation_readiness_with_helper_bindings(
    std::vector<RuntimeIndexedMemberCleanupFunctionRewriteEditScriptValidation>& validations,
    std::vector<RuntimeIndexedMemberCleanupFunctionRewriteStagedApplyPlan>& staged_apply_plans,
    std::vector<RuntimeIndexedMemberCleanupModuleMutationGate>& module_mutation_gates,
    std::vector<RuntimeIndexedMemberCleanupPromotionChecklist>& promotion_checklists,
    std::vector<RuntimeIndexedMemberCleanupPromotionSeam>& promotion_seams,
    std::vector<RuntimeIndexedMemberCleanupProductionReadiness> const& production_readiness,
    std::vector<RuntimeIndexedMemberCleanupTypedPromotionGate>& typed_promotion_gates,
    std::vector<RuntimeIndexedMemberCleanupMutationOperationPlan>& operation_plans,
    std::vector<RuntimeIndexedMemberCleanupMutationOperationValidation>& operation_validations,
    std::vector<RuntimeIndexedMemberCleanupMutationConflictDetection>& conflict_detections,
    std::vector<RuntimeIndexedMemberCleanupMutationApplyAuthorization>& apply_authorizations,
    std::vector<RuntimeIndexedMemberCleanupMutationApplyPreview>& apply_previews,
    std::vector<RuntimeIndexedMemberCleanupMutationPostApplyVerification>& post_apply_verifications,
    std::vector<RuntimeIndexedMemberCleanupMutationPromotionSummary>& promotion_summaries,
    std::vector<RuntimeIndexedMemberCleanupMutationProductionReadiness>& readiness,
    std::vector<RuntimeIndexedMemberCleanupMutationReadinessVerdict>& verdicts,
    std::vector<RuntimeIndexedMemberCleanupMutationRewriteAuthorization>& rewrite_authorizations,
    std::vector<RuntimeIndexedMemberCleanupMutationRewriteExecutionPlan>& rewrite_execution_plans,
    std::vector<RuntimeIndexedMemberCleanupMutationRewriteExecutionVerdict>& rewrite_execution_verdicts,
    std::vector<RuntimeIndexedMemberCleanupMutationRewritePromotionStatus>& rewrite_promotion_statuses,
    std::vector<std::string>& audit_lines,
    std::vector<RuntimeIndexedMemberCleanupHelperOwnedCleanupBindings> const& helper_owned_cleanup_bindings
) {
    refresh_runtime_indexed_member_cleanup_promotion_checklists(
        validations,
        staged_apply_plans,
        module_mutation_gates,
        promotion_checklists,
        promotion_seams,
        production_readiness,
        audit_lines
    );
    refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
        typed_promotion_gates,
        audit_lines,
        helper_owned_cleanup_bindings,
        "runtime-index member cleanup typed-promotion-gate",
        runtime_indexed_member_cleanup_typed_promotion_gate_report
    );
    refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
        operation_plans,
        audit_lines,
        helper_owned_cleanup_bindings,
        "runtime-index member cleanup mutation-operation-plan",
        runtime_indexed_member_cleanup_mutation_operation_plan_report
    );
    refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
        operation_validations,
        audit_lines,
        helper_owned_cleanup_bindings,
        "runtime-index member cleanup mutation-operation-validation",
        runtime_indexed_member_cleanup_mutation_operation_validation_report
    );
    refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
        conflict_detections,
        audit_lines,
        helper_owned_cleanup_bindings,
        "runtime-index member cleanup mutation-conflict-detection",
        runtime_indexed_member_cleanup_mutation_conflict_detection_report
    );
    refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
        apply_authorizations,
        audit_lines,
        helper_owned_cleanup_bindings,
        "runtime-index member cleanup mutation-apply-authorization",
        runtime_indexed_member_cleanup_mutation_apply_authorization_report
    );
    refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
        apply_previews,
        audit_lines,
        helper_owned_cleanup_bindings,
        "runtime-index member cleanup mutation-apply-preview",
        runtime_indexed_member_cleanup_mutation_apply_preview_report
    );
    for (auto& plan : operation_plans) {
        auto const* preview = find_runtime_indexed_member_cleanup_refresh_record(plan, apply_previews);
        if (preview == nullptr || !preview->production_enabled || !preview->actions_applied) {
            continue;
        }
        for (auto& operation : plan.operations) {
            auto const action = std::ranges::find_if(
                preview->actions,
                [&](RuntimeIndexedMemberCleanupMutationApplyPreviewAction const& candidate) {
                    return candidate.kind == operation.kind;
                }
            );
            if (action != preview->actions.end()) {
                operation.applied = action->applied;
            }
        }
        plan.operations_applied = !plan.operations.empty();
        for (auto const& operation : plan.operations) {
            plan.operations_applied = plan.operations_applied && operation.applied;
        }
        plan.report_only = !plan.operations_applied;
        plan.production_enabled = plan.operations_applied && plan.blockers.empty();
        replace_runtime_indexed_member_cleanup_audit_line(
            audit_lines,
            "runtime-index member cleanup mutation-operation-plan",
            plan,
            runtime_indexed_member_cleanup_mutation_operation_plan_report(plan)
        );
    }
    for (auto& validation : operation_validations) {
        auto const* plan = find_runtime_indexed_member_cleanup_refresh_record(validation, operation_plans);
        if (plan == nullptr || !plan->production_enabled) {
            continue;
        }
        validation.report_only = !validation.validation_ready;
        validation.production_enabled = validation.validation_ready && validation.blockers.empty();
        replace_runtime_indexed_member_cleanup_audit_line(
            audit_lines,
            "runtime-index member cleanup mutation-operation-validation",
            validation,
            runtime_indexed_member_cleanup_mutation_operation_validation_report(validation)
        );
    }
    for (auto& detection : conflict_detections) {
        auto const* authorization =
            find_runtime_indexed_member_cleanup_refresh_record(detection, apply_authorizations);
        if (authorization == nullptr || !authorization->production_enabled || !authorization->apply_authorized) {
            continue;
        }
        detection.apply_allowed = authorization->apply_authorized;
        detection.report_only = !detection.apply_allowed;
        detection.production_enabled = detection.apply_allowed && detection.blockers.empty();
        replace_runtime_indexed_member_cleanup_audit_line(
            audit_lines,
            "runtime-index member cleanup mutation-conflict-detection",
            detection,
            runtime_indexed_member_cleanup_mutation_conflict_detection_report(detection)
        );
    }
    refresh_runtime_indexed_member_cleanup_mutation_blockers_with_helper_bindings(
        post_apply_verifications,
        audit_lines,
        helper_owned_cleanup_bindings,
        "runtime-index member cleanup mutation-post-apply-verification",
        runtime_indexed_member_cleanup_mutation_post_apply_verification_report
    );
    for (auto& summary : promotion_summaries) {
        if (remove_helper_drop_binding_blocker_if_ready(summary, helper_owned_cleanup_bindings)) {
            summary.promotion_ready =
                summary.operations_ready &&
                summary.validation_ready &&
                summary.conflict_free &&
                summary.authorization_ready &&
                summary.preview_ready &&
                summary.post_apply_verification_ready &&
                summary.blockers.empty();
            summary.report_only = !summary.promotion_ready;
            summary.production_enabled = summary.promotion_ready;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup mutation-promotion-summary",
                summary,
                runtime_indexed_member_cleanup_mutation_promotion_summary_report(summary)
            );
        }
    }
    for (auto& entry : readiness) {
        if (remove_helper_drop_binding_blocker_if_ready(entry, helper_owned_cleanup_bindings)) {
            for (auto const& summary : promotion_summaries) {
                if (!same_runtime_indexed_member_cleanup_refresh_key(summary, entry)) {
                    continue;
                }
                entry.promotion_ready = summary.promotion_ready;
                entry.post_apply_verification_ready = summary.post_apply_verification_ready;
                entry.authorization_ready = summary.authorization_ready;
                break;
            }
            entry.readiness_ready =
                entry.promotion_ready &&
                entry.post_apply_verification_ready &&
                entry.authorization_ready &&
                entry.ir_mutation_requested &&
                entry.production_gate_enabled &&
                entry.blockers.empty();
            entry.report_only = !entry.readiness_ready;
            entry.production_enabled = entry.readiness_ready;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup mutation-production-readiness",
                entry,
                runtime_indexed_member_cleanup_mutation_production_readiness_report(entry)
            );
        }
    }
    for (auto& verdict : verdicts) {
        for (auto const& entry : readiness) {
            if (!same_runtime_indexed_member_cleanup_refresh_key(entry, verdict)) {
                continue;
            }
            verdict.blocker_count = static_cast<int>(entry.blockers.size());
            verdict.diagnostic_count = static_cast<int>(entry.blockers.size());
            verdict.readiness_ready = entry.readiness_ready;
            verdict.guarded_rewrite_ready =
                entry.readiness_ready &&
                entry.ir_mutation_requested &&
                entry.production_gate_enabled;
            verdict.report_only = !verdict.guarded_rewrite_ready;
            verdict.production_enabled = verdict.guarded_rewrite_ready;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup mutation readiness verdict",
                verdict,
                runtime_indexed_member_cleanup_mutation_readiness_verdict_report(verdict)
            );
        }
    }
    for (auto& authorization : rewrite_authorizations) {
        for (auto const& verdict : verdicts) {
            if (!same_runtime_indexed_member_cleanup_refresh_key(verdict, authorization)) {
                continue;
            }
            authorization.verdict_ready = verdict.readiness_ready;
            authorization.guarded_rewrite_ready = verdict.guarded_rewrite_ready;
            authorization.authorization_ready = verdict.readiness_ready && verdict.guarded_rewrite_ready;
            authorization.rewrite_authorized =
                authorization.authorization_ready && authorization.rewrite_authorization_requested;
            authorization.blockers.clear();
            if (!authorization.verdict_ready) {
                authorization.blockers.push_back("member-cleanup-mutation-readiness-verdict");
            }
            if (!authorization.guarded_rewrite_ready) {
                authorization.blockers.push_back("member-cleanup-mutation-guarded-rewrite");
            }
            authorization.report_only = !authorization.rewrite_authorized;
            authorization.production_enabled = authorization.rewrite_authorized;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup mutation rewrite authorization",
                authorization,
                runtime_indexed_member_cleanup_mutation_rewrite_authorization_report(authorization)
            );
            break;
        }
    }
    for (auto& plan : rewrite_execution_plans) {
        for (auto const& authorization : rewrite_authorizations) {
            if (!same_runtime_indexed_member_cleanup_refresh_key(authorization, plan)) {
                continue;
            }
            plan.authorization_ready = authorization.authorization_ready;
            plan.rewrite_authorized = authorization.rewrite_authorized;
            plan.execution_plan_ready = authorization.authorization_ready && authorization.rewrite_authorized;
            plan.execution_enabled = plan.execution_plan_ready && plan.execution_requested;
            plan.blockers.clear();
            if (!plan.authorization_ready) {
                plan.blockers.push_back("member-cleanup-mutation-rewrite-authorization");
            }
            if (!plan.rewrite_authorized) {
                plan.blockers.push_back("member-cleanup-mutation-rewrite-not-authorized");
            }
            plan.report_only = !plan.execution_enabled;
            plan.production_enabled = plan.execution_enabled;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup mutation rewrite execution-plan",
                plan,
                runtime_indexed_member_cleanup_mutation_rewrite_execution_plan_report(plan)
            );
            break;
        }
    }
    for (auto& verdict : rewrite_execution_verdicts) {
        for (auto const& plan : rewrite_execution_plans) {
            if (!same_runtime_indexed_member_cleanup_refresh_key(plan, verdict)) {
                continue;
            }
            auto const diagnostics = runtime_indexed_member_cleanup_mutation_rewrite_execution_plan_diagnostics(plan);
            verdict.blocker_count = static_cast<int>(plan.blockers.size());
            verdict.diagnostic_count = static_cast<int>(diagnostics.size());
            verdict.execution_plan_ready = plan.execution_plan_ready;
            verdict.execution_enabled = plan.execution_enabled;
            verdict.report_only = !verdict.execution_enabled;
            verdict.production_enabled = verdict.execution_enabled;
            replace_runtime_indexed_member_cleanup_audit_line(
                audit_lines,
                "runtime-index member cleanup mutation rewrite execution verdict",
                verdict,
                runtime_indexed_member_cleanup_mutation_rewrite_execution_verdict_report(verdict)
            );
            break;
        }
    }
    for (auto& status : rewrite_promotion_statuses) {
        auto const* matched_authorization =
            find_runtime_indexed_member_cleanup_refresh_record(status, rewrite_authorizations);
        auto const* matched_plan =
            find_runtime_indexed_member_cleanup_refresh_record(status, rewrite_execution_plans);
        auto const* matched_verdict =
            find_runtime_indexed_member_cleanup_refresh_record(status, rewrite_execution_verdicts);
        if (matched_authorization == nullptr || matched_plan == nullptr || matched_verdict == nullptr) {
            continue;
        }
        status.authorization_ready =
            matched_authorization->authorization_ready && matched_authorization->rewrite_authorized;
        status.execution_plan_ready =
            matched_plan->execution_plan_ready && matched_plan->execution_enabled;
        status.execution_verdict_ready =
            matched_verdict->execution_plan_ready && matched_verdict->execution_enabled;
        status.promotion_ready =
            status.authorization_ready && status.execution_plan_ready && status.execution_verdict_ready;
        status.blocker_count = matched_verdict->blocker_count;
        status.diagnostic_count = matched_verdict->diagnostic_count;
        status.report_only = !status.promotion_ready;
        status.production_enabled = status.promotion_ready;
        replace_runtime_indexed_member_cleanup_audit_line(
            audit_lines,
            "runtime-index member cleanup mutation rewrite promotion-status",
            status,
            runtime_indexed_member_cleanup_mutation_rewrite_promotion_status_report(status)
        );
    }
}

auto declared_owned_cleanup_declarations_for_runtime_indexed_cleanup(
    syntax::ModuleSyntax const& module
) -> std::vector<OwnedCleanupDeclaration> {
    auto candidates = semantics::collect_semantic_owned_cleanup_implementation_candidates(module);
    auto implementations = semantics::collect_semantic_owned_cleanup_implementations(candidates);
    auto declarations = std::vector<OwnedCleanupDeclaration> {};
    for (auto const& implementation : implementations) {
        if (implementation.origin != semantics::OwnedCleanupImplementationOrigin::semantic_candidate ||
            !implementation.proven ||
            !implementation.body.finite) {
            continue;
        }
        add_owned_cleanup_declaration(
            declarations,
            OwnedCleanupDeclaration {
                .symbol_name = implementation.abi_symbol_name,
                .source_type_name = implementation.source_type_name,
                .discovery_line = implementation.declaration_line,
                .emit_declaration = true,
            }
        );
    }
    return declarations;
}

auto register_unique_module_symbol(
    ModuleSymbolRegistry& registry,
    std::unordered_set<std::string>& emitted_symbols,
    std::string const& symbol_name,
    std::string category,
    std::size_t line,
    diagnostics::DiagnosticBag& diagnostics
) -> bool {
    if (symbol_name.empty()) {
        return true;
    }
    if (emitted_symbols.contains(symbol_name)) {
        return true;
    }
    emitted_symbols.insert(symbol_name);
    return registry.register_symbol(symbol_name, std::move(category), line, diagnostics);
}

auto validate_prelude_module_symbols(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    std::vector<ConcurrencyRuntimeOperation> const& concurrency_runtime_operations,
    std::vector<OwnedCleanupDeclaration> const& owned_cleanup_declarations,
    std::vector<DynamicArrayRuntimeOperation> const& dynamic_array_runtime_operations,
    std::vector<std::string> const& owned_cleanup_symbols,
    ModuleSymbolRegistry& registry,
    diagnostics::DiagnosticBag& diagnostics
) -> bool {
    auto emitted_symbols = std::unordered_set<std::string> {};
    for (auto const& function : module.functions) {
        if (is_uninstantiated_generic_function(function)) {
            continue;
        }
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            continue;
        }
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            signature->second.symbol_name,
            "source function symbol",
            function.line,
            diagnostics
        );
    }
    for (auto const& foreign_export : module.foreign_exports) {
        auto const& function = foreign_export.function;
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            continue;
        }
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            signature->second.symbol_name,
            "foreign export",
            function.line,
            diagnostics
        );
    }
    for (auto const& function_ptr : context.generic_function_specializations) {
        auto const& function = *function_ptr;
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            continue;
        }
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            signature->second.symbol_name,
            "generated generic function specialization",
            function.line,
            diagnostics
        );
    }
    for (auto const& method : context.methods) {
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            method.signature.symbol_name,
            "generated method symbol",
            1,
            diagnostics
        );
    }
    for (auto const& specialization : context.generic_method_specializations) {
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            specialization.symbol_name,
            "generated method symbol",
            specialization.source_method == nullptr ? 1 : specialization.source_method->line,
            diagnostics
        );
    }
    for (auto const& table : context.interface_dispatch_tables) {
        if (!can_emit_interface_dispatch_table(table)) {
            continue;
        }
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            table.symbol_name,
            "interface dispatch table",
            1,
            diagnostics
        );
        for (auto const& slot : table.slots) {
            register_unique_module_symbol(
                registry,
                emitted_symbols,
                slot.thunk_symbol_name,
                "interface dispatch thunk",
                1,
                diagnostics
            );
        }
    }
    for (auto const& declaration : context.foreign_declarations) {
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            declaration.symbol_name,
            "foreign declaration",
            1,
            diagnostics
        );
    }
    for (auto const& declaration : context.imported_declarations) {
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            declaration.symbol_name,
            "imported function declaration",
            1,
            diagnostics
        );
    }
    for (auto operation : concurrency_runtime_operations) {
        auto runtime_call = concurrency_runtime_call(operation);
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            std::string {runtime_call.symbol_name},
            "runtime prelude declaration",
            1,
            diagnostics
        );
    }
    for (auto operation : dynamic_array_runtime_operations) {
        auto runtime_call = dynamic_array_runtime_call(operation);
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            std::string {runtime_call.symbol_name},
            "dynamic array runtime prelude declaration",
            1,
            diagnostics
        );
    }
    for (auto const& symbol_name : owned_cleanup_symbols) {
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            symbol_name,
            "owned cleanup definition",
            1,
            diagnostics
        );
    }
    for (auto const& declaration : owned_cleanup_declarations) {
        if (!declaration.emit_declaration ||
            emitted_symbols.contains(declaration.symbol_name)) {
            continue;
        }
        register_unique_module_symbol(
            registry,
            emitted_symbols,
            declaration.symbol_name,
            "planned drop declaration",
            declaration.discovery_line,
            diagnostics
        );
    }
    return !diagnostics.has_errors();
}

auto validate_generated_definition_symbols(
    std::vector<GeneratedModuleSymbol> const& generated_symbols,
    ModuleSymbolRegistry& registry,
    diagnostics::DiagnosticBag& diagnostics
) -> bool {
    for (auto const& symbol : generated_symbols) {
        registry.register_symbol(
            symbol.symbol_name,
            symbol.category,
            symbol.line,
            diagnostics
        );
    }
    return !diagnostics.has_errors();
}

auto validate_generated_type_symbols(
    std::vector<GeneratedModuleSymbol> const& generated_symbols,
    ModuleSymbolRegistry& registry,
    diagnostics::DiagnosticBag& diagnostics
) -> bool {
    for (auto const& symbol : generated_symbols) {
        registry.register_type_symbol(
            symbol.symbol_name,
            symbol.category,
            symbol.line,
            diagnostics
        );
    }
    return !diagnostics.has_errors();
}

auto has_authorized_dynamic_array_owned_element_cleanup(
    std::string const& owner_name,
    std::string const& element_source_type_name,
    std::string_view package_name,
    std::vector<semantics::OwnedCleanupLoweringAuthorization> const& authorizations
) -> bool {
    auto const expected_owner_name = owner_name + ".element";
    auto const expected_symbol_name =
        semantics::owned_cleanup_abi_symbol_name(package_name, element_source_type_name);
    auto const fixture_symbol_name =
        semantics::owned_cleanup_abi_symbol_name(element_source_type_name);
    return std::ranges::any_of(
        authorizations,
        [&](semantics::OwnedCleanupLoweringAuthorization const& authorization) {
            return authorization.authorized &&
                authorization.site.owner_name == expected_owner_name &&
                authorization.site.source_type_name == element_source_type_name &&
                (authorization.site.abi_symbol_name == expected_symbol_name ||
                 authorization.site.abi_symbol_name == fixture_symbol_name);
        }
    );
}

auto can_lower_dynamic_array_parameter_descriptor(
    syntax::ParameterSyntax const& parameter,
    DynamicSequenceSourceType const& sequence,
    std::string_view package_name,
    LlvmIrEmissionOptions const& options
) -> bool {
    return options.fixture_enable_dynamic_array_parameter_descriptors ||
        is_scalar_or_nonowning_source_type(sequence.element_source_type_name) ||
        has_authorized_dynamic_array_owned_element_cleanup(
            parameter.name,
            sequence.element_source_type_name,
            package_name,
            options.semantic_owned_cleanup_lowering_authorizations
        );
}

void enable_dynamic_array_parameter_descriptors(
    syntax::ModuleSyntax const& module,
    LoweringContext& context,
    LlvmIrEmissionOptions const& options
) {
    for (auto const& function : module.functions) {
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            continue;
        }
        for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
            if (index >= signature->second.parameter_types.size()) {
                continue;
            }
            auto source_type_name = render_source_type_name(function.parameters[index].type);
            auto sequence = dynamic_sequence_source_type(source_type_name);
            if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array) {
                continue;
            }
            if (!can_lower_dynamic_array_parameter_descriptor(
                    function.parameters[index],
                    *sequence,
                    module.package_name,
                    options
                )) {
                continue;
            }
            signature->second.parameter_types[index] = std::string {dynamic_array_descriptor_llvm_type()};
            signature->second.parameter_signedness[index] = IntegerSignedness::not_integer;
        }
    }
}

auto has_bound_dynamic_array_parameter_descriptor(
    semantics::SemanticDynamicArrayDescriptorSummary const& descriptor,
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> bool {
    for (auto const& function : module.functions) {
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            continue;
        }
        for (auto index = std::size_t {0}; index < function.parameters.size(); ++index) {
            if (index >= signature->second.parameter_types.size()) {
                continue;
            }
            if (function.parameters[index].name != descriptor.owner_name) {
                continue;
            }
            if (render_source_type_name(function.parameters[index].type) != descriptor.source_type_name) {
                continue;
            }
            if (signature->second.parameter_types[index] == dynamic_array_descriptor_llvm_type()) {
                return true;
            }
        }
    }
    return false;
}

auto has_dynamic_array_parameter_descriptor_origin(
    semantics::SemanticDynamicArrayDescriptorSummary const& descriptor,
    syntax::ModuleSyntax const& module
) -> bool {
    for (auto const& function : module.functions) {
        for (auto const& parameter : function.parameters) {
            if (parameter.name != descriptor.owner_name) {
                continue;
            }
            if (render_source_type_name(parameter.type) == descriptor.source_type_name) {
                return true;
            }
        }
    }
    return false;
}

void collect_concurrency_runtime_operations(
    syntax::ExpressionSyntax const& expression,
    semantics::SemanticAnalysisResult const& semantic_result,
    std::string_view package_name,
    std::vector<std::string> const& owned_cleanup_symbols,
    std::vector<ConcurrencyRuntimeOperation>& operations
) {
    auto abandoned_result_requires_synchronization = [
        &expression,
        &semantic_result,
        package_name,
        &owned_cleanup_symbols
    ]() {
        auto expected_kind = expression.kind == syntax::ExpressionKind::thread
            ? semantics::ConcurrencyExpressionKind::thread
            : semantics::ConcurrencyExpressionKind::task;
        return std::ranges::any_of(
            semantic_result.concurrency_expressions,
            [
                &expression,
                expected_kind,
                package_name,
                &owned_cleanup_symbols
            ](semantics::ConcurrencyExpressionSummary const& summary) {
                if (summary.line != expression.line || summary.expression_kind != expected_kind) {
                    return false;
                }
                auto sequence = dynamic_sequence_source_type(summary.result_type_name);
                if (sequence.has_value() &&
                    sequence->kind == DynamicSequenceKind::dynamic_array) {
                    return true;
                }
                auto const cleanup_symbol = semantics::owned_cleanup_abi_symbol_name(
                    package_name,
                    summary.result_type_name
                );
                return std::ranges::find(owned_cleanup_symbols, cleanup_symbol) !=
                    owned_cleanup_symbols.end();
            }
        );
    };
    if (expression.kind == syntax::ExpressionKind::thread) {
        operations.push_back(ConcurrencyRuntimeOperation::spawn_thread);
        operations.push_back(ConcurrencyRuntimeOperation::spawn_failed);
        if (abandoned_result_requires_synchronization()) {
            operations.push_back(ConcurrencyRuntimeOperation::join_thread);
        }
        operations.push_back(ConcurrencyRuntimeOperation::destroy_handle);
    }
    if (expression.kind == syntax::ExpressionKind::task) {
        operations.push_back(ConcurrencyRuntimeOperation::spawn_task);
        operations.push_back(ConcurrencyRuntimeOperation::spawn_failed);
        if (abandoned_result_requires_synchronization()) {
            operations.push_back(ConcurrencyRuntimeOperation::await_task);
        }
        operations.push_back(ConcurrencyRuntimeOperation::destroy_handle);
    }
    if (expression.kind == syntax::ExpressionKind::unary && expression.text == "await") {
        operations.push_back(ConcurrencyRuntimeOperation::await_task);
        operations.push_back(ConcurrencyRuntimeOperation::destroy_handle);
    }
    if (expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::member_access &&
        expression.left->text == "join") {
        operations.push_back(ConcurrencyRuntimeOperation::join_thread);
        operations.push_back(ConcurrencyRuntimeOperation::destroy_handle);
    }
}

auto collect_concurrency_runtime_operations(
    syntax::ModuleSyntax const& module,
    semantics::SemanticAnalysisResult const& semantic_result,
    std::vector<std::string> const& owned_cleanup_symbols
)
    -> std::vector<ConcurrencyRuntimeOperation> {
    auto operations = std::vector<ConcurrencyRuntimeOperation> {};
    walk_module_expressions(module, [
        &operations,
        &semantic_result,
        &module,
        &owned_cleanup_symbols
    ](syntax::ExpressionSyntax const& expression) {
        collect_concurrency_runtime_operations(
            expression,
            semantic_result,
            module.package_name,
            owned_cleanup_symbols,
            operations
        );
    });
    return operations;
}

auto is_dynamic_array_default_constructor(syntax::ExpressionSyntax const& expression) -> bool {
    return expression.kind == syntax::ExpressionKind::call &&
        expression.left != nullptr &&
        expression.left->kind == syntax::ExpressionKind::name &&
        expression.left->text == "DynamicArray" &&
        expression.arguments.empty();
}

auto is_dynamic_array_source_type(syntax::TypeSyntax const& type) -> bool {
    auto sequence = dynamic_sequence_source_type(render_source_type_name(type));
    return sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array;
}

auto is_dynamic_array_local_constructor_origin(
    syntax::StatementSyntax const& statement,
    semantics::SemanticDynamicArrayDescriptorSummary const& descriptor
) -> bool {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        statement.name == descriptor.owner_name &&
        statement.line == descriptor.line &&
        !statement.annotated_type.name.empty() &&
        render_source_type_name(statement.annotated_type) == descriptor.source_type_name &&
        is_dynamic_array_default_constructor(statement.expression)) {
        return true;
    }
    return std::ranges::any_of(statement.nested_statements, [&](auto const& nested_statement) {
        return is_dynamic_array_local_constructor_origin(nested_statement, descriptor);
    });
}

auto has_dynamic_array_local_constructor_origin(
    semantics::SemanticDynamicArrayDescriptorSummary const& descriptor,
    syntax::ModuleSyntax const& module
) -> bool {
    for (auto const& function : module.functions) {
        for (auto const& statement : function.body_statements) {
            if (is_dynamic_array_local_constructor_origin(statement, descriptor)) {
                return true;
            }
        }
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            for (auto const& statement : method.body_statements) {
                if (is_dynamic_array_local_constructor_origin(statement, descriptor)) {
                    return true;
                }
            }
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            for (auto const& statement : method.body_statements) {
                if (is_dynamic_array_local_constructor_origin(statement, descriptor)) {
                    return true;
                }
            }
        }
    }
    return false;
}

auto is_view_source_type(syntax::TypeSyntax const& type) -> bool {
    auto sequence = dynamic_sequence_source_type(render_source_type_name(type));
    return sequence.has_value() &&
        (sequence->kind == DynamicSequenceKind::view ||
         sequence->kind == DynamicSequenceKind::shared_view ||
         sequence->kind == DynamicSequenceKind::exclusive_view);
}

auto choice_variant_payload(
    std::vector<syntax::ChoiceSyntax> const& choices,
    std::string_view variant_name,
    std::size_t payload_index
) -> syntax::NamedTypeSyntax const* {
    for (auto const& choice : choices) {
        for (auto const& variant : choice.variants) {
            if (variant.name == variant_name && payload_index < variant.payloads.size()) {
                return &variant.payloads[payload_index];
            }
        }
    }
    return nullptr;
}

auto record_field_source_type(
    LoweringContext const& context,
    std::string_view record_source_type,
    std::string_view field_name
) -> std::optional<std::string> {
    auto record = context.records.find(std::string {record_source_type});
    if (record == context.records.end()) {
        return std::nullopt;
    }
    for (auto const& field : record->second.fields) {
        if (field.name == field_name && !field.source_type_name.empty()) {
            return field.source_type_name;
        }
    }
    return std::nullopt;
}

auto source_type_for_member_path(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string> const& source_type_names
) -> std::optional<std::string> {
    if (expression.kind == syntax::ExpressionKind::name) {
        auto found = source_type_names.find(expression.text);
        return found == source_type_names.end()
            ? std::nullopt
            : std::optional<std::string> {found->second};
    }
    if (expression.kind != syntax::ExpressionKind::member_access || expression.left == nullptr) {
        return std::nullopt;
    }

    auto base_source_type = source_type_for_member_path(*expression.left, context, source_type_names);
    if (!base_source_type.has_value()) {
        return std::nullopt;
    }
    auto record_source_type = pointer_pointee_source_type_name(*base_source_type);
    return record_field_source_type(
        context,
        record_source_type.value_or(*base_source_type),
        expression.text
    );
}

struct IndexedSequenceUse {
    bool views;
    bool found = false;
};

void collect_source_type_names(
    syntax::ExpressionSyntax const& expression,
    std::vector<syntax::ChoiceSyntax> const& choices,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string>& source_type_names,
    IndexedSequenceUse* indexed_use
);

void collect_source_type_names(
    syntax::StatementSyntax const& statement,
    std::vector<syntax::ChoiceSyntax> const& choices,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string>& source_type_names,
    IndexedSequenceUse* indexed_use = nullptr
) {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.name.empty() &&
        !statement.annotated_type.name.empty()) {
        source_type_names[statement.name] = render_source_type_name(statement.annotated_type);
    }
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.name.empty() &&
        statement.annotated_type.name.empty()) {
        auto state = FunctionLoweringState {};
        state.source_type_names = source_type_names;
        if (auto inferred_type = source_type_name_for_expression(statement.expression, context, state)) {
            source_type_names[statement.name] = std::move(*inferred_type);
        }
    }
    collect_source_type_names(statement.expression, choices, context, source_type_names, indexed_use);
    collect_source_type_names(statement.assignment_target, choices, context, source_type_names, indexed_use);
    // Inspect the body before a later loop can reuse the same item name.
    if (indexed_use && statement.kind == syntax::StatementKind::for_statement) {
        auto state = FunctionLoweringState {};
        state.source_type_names = source_type_names;
        if (auto iterable = source_type_name_for_expression(statement.expression, context, state)) {
            if (auto element = array_element_source_type_name(*iterable)) {
                state.source_type_names[statement.name] = *element;
            } else if (auto sequence = dynamic_sequence_source_type(*iterable)) {
                state.source_type_names[statement.name] = sequence->element_source_type_name;
            }
        }
        for (auto const& nested : statement.nested_statements) {
            collect_source_type_names(nested, choices, context, state.source_type_names, indexed_use);
        }
    } else {
        for (auto const& nested : statement.nested_statements) {
            collect_source_type_names(nested, choices, context, source_type_names, indexed_use);
        }
    }
    for (auto const& alternate_statement : statement.alternate_statements) {
        collect_source_type_names(alternate_statement, choices, context, source_type_names, indexed_use);
    }
    for (auto const& switch_case : statement.switch_cases) {
        if (switch_case.pattern.kind == syntax::ExpressionKind::call &&
            switch_case.pattern.left != nullptr &&
            switch_case.pattern.left->kind == syntax::ExpressionKind::name) {
            for (auto payload_index = std::size_t {0};
                 payload_index < switch_case.pattern.arguments.size();
                 ++payload_index) {
                auto const& argument = switch_case.pattern.arguments[payload_index];
                auto const* payload = choice_variant_payload(
                    choices,
                    switch_case.pattern.left->text,
                    payload_index
                );
                if (argument.kind == syntax::ExpressionKind::name &&
                    payload != nullptr &&
                    !payload->type.name.empty()) {
                    source_type_names[argument.text] = render_source_type_name(payload->type);
                }
            }
        }
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr) {
                collect_source_type_names(*case_statement, choices, context, source_type_names, indexed_use);
            }
        }
    }
}

void collect_source_type_names(
    syntax::ExpressionSyntax const& expression,
    std::vector<syntax::ChoiceSyntax> const& choices,
    LoweringContext const& context,
    std::unordered_map<std::string, std::string>& source_type_names,
    IndexedSequenceUse* indexed_use
) {
    if (indexed_use && !indexed_use->found &&
        expression.kind == syntax::ExpressionKind::index_access && expression.left) {
        auto base = source_type_for_member_path(*expression.left, context, source_type_names);
        indexed_use->found = base && (indexed_use->views
            ? view_element_source_type_name(*base).has_value()
            : dynamic_array_element_source_type_name(*base).has_value());
    }
    for (auto const& argument : expression.arguments) {
        collect_source_type_names(argument, choices, context, source_type_names, indexed_use);
    }
    for (auto const& nested_statement : expression.nested_statements) {
        if (nested_statement != nullptr) {
            collect_source_type_names(*nested_statement, choices, context, source_type_names, indexed_use);
        }
    }
    if (expression.left != nullptr) {
        collect_source_type_names(*expression.left, choices, context, source_type_names, indexed_use);
    }
    if (expression.right != nullptr) {
        collect_source_type_names(*expression.right, choices, context, source_type_names, indexed_use);
    }
    if (expression.alternate != nullptr) {
        collect_source_type_names(*expression.alternate, choices, context, source_type_names, indexed_use);
    }
}

void collect_dynamic_array_owner_names(
    syntax::ExpressionSyntax const& expression,
    std::vector<syntax::ChoiceSyntax> const& choices,
    std::unordered_set<std::string>& owner_names
);

void collect_dynamic_array_owner_names(
    syntax::StatementSyntax const& statement,
    std::vector<syntax::ChoiceSyntax> const& choices,
    std::unordered_set<std::string>& owner_names
) {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.name.empty() &&
        !statement.annotated_type.name.empty() &&
        is_dynamic_array_source_type(statement.annotated_type)) {
        owner_names.insert(statement.name);
    }
    collect_dynamic_array_owner_names(statement.expression, choices, owner_names);
    collect_dynamic_array_owner_names(statement.assignment_target, choices, owner_names);
    for (auto const& nested_statement : statement.nested_statements) {
        collect_dynamic_array_owner_names(nested_statement, choices, owner_names);
    }
    for (auto const& alternate_statement : statement.alternate_statements) {
        collect_dynamic_array_owner_names(alternate_statement, choices, owner_names);
    }
    for (auto const& switch_case : statement.switch_cases) {
        if (switch_case.pattern.kind == syntax::ExpressionKind::call &&
            switch_case.pattern.left != nullptr &&
            switch_case.pattern.left->kind == syntax::ExpressionKind::name) {
            for (auto payload_index = std::size_t {0};
                 payload_index < switch_case.pattern.arguments.size();
                 ++payload_index) {
                auto const& argument = switch_case.pattern.arguments[payload_index];
                auto const* payload = choice_variant_payload(
                    choices,
                    switch_case.pattern.left->text,
                    payload_index
                );
                if (argument.kind == syntax::ExpressionKind::name &&
                    payload != nullptr &&
                    is_dynamic_array_source_type(payload->type)) {
                    owner_names.insert(argument.text);
                }
            }
        }
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr) {
                collect_dynamic_array_owner_names(*case_statement, choices, owner_names);
            }
        }
    }
}

void collect_dynamic_array_owner_names(
    syntax::ExpressionSyntax const& expression,
    std::vector<syntax::ChoiceSyntax> const& choices,
    std::unordered_set<std::string>& owner_names
) {
    for (auto const& argument : expression.arguments) {
        collect_dynamic_array_owner_names(argument, choices, owner_names);
    }
    for (auto const& nested_statement : expression.nested_statements) {
        if (nested_statement != nullptr) {
            collect_dynamic_array_owner_names(*nested_statement, choices, owner_names);
        }
    }
    if (expression.left != nullptr) {
        collect_dynamic_array_owner_names(*expression.left, choices, owner_names);
    }
    if (expression.right != nullptr) {
        collect_dynamic_array_owner_names(*expression.right, choices, owner_names);
    }
    if (expression.alternate != nullptr) {
        collect_dynamic_array_owner_names(*expression.alternate, choices, owner_names);
    }
}

void collect_dynamic_array_owner_names(
    syntax::StatementSyntax const& statement,
    std::unordered_set<std::string>& owner_names
) {
    collect_dynamic_array_owner_names(statement, std::vector<syntax::ChoiceSyntax> {}, owner_names);
}

void collect_view_owner_names(
    syntax::StatementSyntax const& statement,
    std::unordered_set<std::string>& owner_names
) {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.name.empty() &&
        !statement.annotated_type.name.empty() &&
        is_view_source_type(statement.annotated_type)) {
        owner_names.insert(statement.name);
    }
    for (auto const& nested_statement : statement.nested_statements) {
        collect_view_owner_names(nested_statement, owner_names);
    }
    for (auto const& alternate_statement : statement.alternate_statements) {
        collect_view_owner_names(alternate_statement, owner_names);
    }
    for (auto const& switch_case : statement.switch_cases) {
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr) {
                collect_view_owner_names(*case_statement, owner_names);
            }
        }
    }
}

auto has_dynamic_array_index_read(
    syntax::FunctionSyntax const& function,
    std::vector<syntax::ChoiceSyntax> const& choices,
    LoweringContext const& context
) -> bool {
    auto owner_names = std::unordered_set<std::string> {};
    auto state = FunctionLoweringState {};
    for (auto const& parameter : function.parameters) {
        if (!parameter.name.empty() && is_dynamic_array_source_type(parameter.type)) {
            owner_names.insert(parameter.name);
        }
        if (!parameter.name.empty() && !parameter.type.name.empty()) {
            state.source_type_names[parameter.name] = render_source_type_name(parameter.type);
        }
        if (parameter.name == "this" &&
            (parameter.type.name == "This" ||
             parameter.type.name == "shared.This" ||
             parameter.type.name == "exclusive.This")) {
            owner_names.insert(parameter.name);
        }
    }
    auto indexed_use = IndexedSequenceUse {.views = false};
    for (auto const& statement : function.body_statements) {
        collect_dynamic_array_owner_names(statement, choices, owner_names);
        collect_source_type_names(statement, choices, context, state.source_type_names, &indexed_use);
        if (indexed_use.found) {
            return true;
        }
    }
    auto found = false;
    walk_function_expressions(function, [&owner_names, &state, &found, &context](syntax::ExpressionSyntax const& expression) {
        if (found ||
            expression.kind != syntax::ExpressionKind::index_access ||
            expression.left == nullptr) {
            return;
        }
        if (expression.left->kind == syntax::ExpressionKind::name &&
            owner_names.contains(expression.left->text)) {
            found = true;
            return;
        }
        auto source_type = source_type_name_for_expression(*expression.left, context, state);
        found = source_type.has_value() &&
            dynamic_array_element_source_type_name(*source_type).has_value();
    });
    return found;
}

auto has_runtime_fixed_array_index_read(
    syntax::FunctionSyntax const& function,
    std::vector<syntax::ChoiceSyntax> const& choices,
    LoweringContext const& context,
    CoroutinePlan const* coroutine = nullptr
) -> bool {
    auto state = FunctionLoweringState {};
    for (auto const& parameter : function.parameters) {
        if (!parameter.name.empty() && !parameter.type.name.empty()) {
            state.source_type_names[parameter.name] = render_source_type_name(parameter.type);
        }
    }
    for (auto const& statement : function.body_statements) {
        collect_source_type_names(statement, choices, context, state.source_type_names);
    }

    if (coroutine) {
        for (auto const& point : coroutine->suspensions) {
            if (!point.scope_exit && array_element_source_type_name(point.awaited_task.source_type)) {
                auto const& binding = function.body_statements[point.statement_index];
                state.source_type_names[binding.name] = point.awaited_task.source_type;
            }
        }
    }
    auto found = false;
    walk_function_expressions(function, [&context, &found, &state](syntax::ExpressionSyntax const& expression) {
        if (found ||
            expression.kind != syntax::ExpressionKind::index_access ||
            expression.left == nullptr ||
            expression.arguments.empty() ||
            !is_runtime_index_expression(expression.arguments.front())) {
            return;
        }

        auto base_source_type = source_type_name_for_expression(*expression.left, context, state);
        if (base_source_type) {
            auto resolved = resolved_source_type_alias_name(*base_source_type, context);
            found = resolved && array_element_source_type_name(*resolved).has_value();
        }
    });
    return found;
}

auto has_dynamic_array_append_call(
    syntax::FunctionSyntax const& function,
    std::vector<syntax::ChoiceSyntax> const& choices,
    LoweringContext const& context
) -> bool {
    auto owner_names = std::unordered_set<std::string> {};
    auto state = FunctionLoweringState {};
    for (auto const& parameter : function.parameters) {
        if (!parameter.name.empty() && !parameter.type.name.empty()) {
            state.source_type_names[parameter.name] = render_source_type_name(parameter.type);
        }
        if (!parameter.name.empty() && is_dynamic_array_source_type(parameter.type)) {
            owner_names.insert(parameter.name);
        }
        if (parameter.name == "this" &&
            (parameter.type.name == "This" ||
             parameter.type.name == "shared.This" ||
             parameter.type.name == "exclusive.This")) {
            owner_names.insert(parameter.name);
        }
    }
    for (auto const& statement : function.body_statements) {
        collect_dynamic_array_owner_names(statement, owner_names);
        collect_source_type_names(statement, choices, context, state.source_type_names);
    }

    auto found = false;
    walk_function_expressions(function, [&context, &found, &owner_names, &state](
        syntax::ExpressionSyntax const& expression
    ) {
        if (found ||
            expression.kind != syntax::ExpressionKind::call ||
            expression.left == nullptr ||
            expression.left->kind != syntax::ExpressionKind::member_access ||
            expression.left->text != "push" ||
            expression.left->left == nullptr) {
            return;
        }
        auto const& receiver = *expression.left->left;
        if (receiver.kind == syntax::ExpressionKind::name &&
            owner_names.contains(receiver.text)) {
            found = true;
            return;
        }
        auto source_type = source_type_name_for_expression(receiver, context, state);
        found = source_type.has_value() &&
            dynamic_array_element_source_type_name(*source_type).has_value();
    });
    return found;
}

auto has_view_index_read(
    syntax::FunctionSyntax const& function,
    std::vector<syntax::ChoiceSyntax> const& choices,
    LoweringContext const& context,
    syntax::TypeSyntax const* receiver_type = nullptr
) -> bool {
    auto owner_names = std::unordered_set<std::string> {};
    auto state = FunctionLoweringState {};
    for (auto const& parameter : function.parameters) {
        if (!parameter.name.empty() && is_view_source_type(parameter.type)) {
            owner_names.insert(parameter.name);
        }
        if (!parameter.name.empty() && !parameter.type.name.empty()) {
            state.source_type_names[parameter.name] = render_source_type_name(
                receiver_type && parameter.name == "this" ? *receiver_type : parameter.type
            );
        }
    }
    auto indexed_use = IndexedSequenceUse {.views = true};
    for (auto const& statement : function.body_statements) {
        collect_view_owner_names(statement, owner_names);
        collect_source_type_names(statement, choices, context, state.source_type_names, &indexed_use);
        if (indexed_use.found) {
            return true;
        }
    }

    auto found = false;
    walk_function_expressions(function, [&context, &found, &owner_names, &state](
        syntax::ExpressionSyntax const& expression
    ) {
        if (found ||
            expression.kind != syntax::ExpressionKind::index_access ||
            expression.left == nullptr) {
            return;
        }
        if (expression.left->kind == syntax::ExpressionKind::name &&
            owner_names.contains(expression.left->text)) {
            found = true;
            return;
        }
        auto source_type = source_type_name_for_expression(*expression.left, context, state);
        found = source_type.has_value() &&
            view_element_source_type_name(*source_type).has_value();
    });
    return found;
}

auto has_dynamic_array_index_read(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> bool {
    for (auto const& function : module.functions) {
        if (has_dynamic_array_index_read(function, module.choices, context)) {
            return true;
        }
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            if (has_dynamic_array_index_read(method, module.choices, context)) {
                return true;
            }
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            if (has_dynamic_array_index_read(method, module.choices, context)) {
                return true;
            }
        }
    }
    return false;
}

auto has_runtime_fixed_array_index_read(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> bool {
    for (auto const& function : module.functions) {
        if (has_runtime_fixed_array_index_read(function, module.choices, context)) {
            return true;
        }
    }
    for (auto const& foreign_export : module.foreign_exports) {
        if (has_runtime_fixed_array_index_read(foreign_export.function, module.choices, context)) {
            return true;
        }
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            if (has_runtime_fixed_array_index_read(method, module.choices, context)) {
                return true;
            }
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            if (has_runtime_fixed_array_index_read(method, module.choices, context)) {
                return true;
            }
        }
    }
    return false;
}

auto has_dynamic_array_append_call(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> bool {
    for (auto const& function : module.functions) {
        if (has_dynamic_array_append_call(function, module.choices, context)) {
            return true;
        }
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            if (has_dynamic_array_append_call(method, module.choices, context)) {
                return true;
            }
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            if (has_dynamic_array_append_call(method, module.choices, context)) {
                return true;
            }
        }
    }
    return false;
}

auto has_lowerable_dynamic_array_parameter(
    syntax::FunctionSyntax const& function,
    std::string_view package_name,
    LlvmIrEmissionOptions const& options
) -> bool {
    for (auto const& parameter : function.parameters) {
        auto source_type_name = render_source_type_name(parameter.type);
        auto sequence = dynamic_sequence_source_type(source_type_name);
        if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array) {
            continue;
        }
        if (can_lower_dynamic_array_parameter_descriptor(
                parameter,
                *sequence,
                package_name,
                options
            )) {
            return true;
        }
    }
    return false;
}

auto has_lowerable_dynamic_array_parameter(
    syntax::ModuleSyntax const& module,
    LlvmIrEmissionOptions const& options
) -> bool {
    for (auto const& function : module.functions) {
        if (has_lowerable_dynamic_array_parameter(function, module.package_name, options)) {
            return true;
        }
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            if (has_lowerable_dynamic_array_parameter(method, module.package_name, options)) {
                return true;
            }
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            if (has_lowerable_dynamic_array_parameter(method, module.package_name, options)) {
                return true;
            }
        }
    }
    return false;
}

auto has_view_index_read(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> bool {
    for (auto const& function : module.functions) {
        if (has_view_index_read(function, module.choices, context)) {
            return true;
        }
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            if (has_view_index_read(method, module.choices, context, &implementation.receiver_type)) {
                return true;
            }
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            if (has_view_index_read(method, module.choices, context, &extension.receiver_type)) {
                return true;
            }
        }
    }
    return false;
}

auto has_dynamic_array_choice_payload(
    std::vector<syntax::ChoiceSyntax> const& choices
) -> bool {
    for (auto const& choice : choices) {
        for (auto const& variant : choice.variants) {
            for (auto const& payload : variant.payloads) {
                if (dynamic_array_element_source_type_name(render_source_type_name(payload.type)).has_value()) {
                    return true;
                }
            }
        }
    }
    return false;
}

auto has_dynamic_array_choice_payload(syntax::ModuleSyntax const& module) -> bool {
    return has_dynamic_array_choice_payload(module.choices);
}

void push_dynamic_array_runtime_operation_once(
    std::vector<DynamicArrayRuntimeOperation>& operations,
    DynamicArrayRuntimeOperation operation
) {
    if (std::ranges::find(operations, operation) == operations.end()) {
        operations.push_back(operation);
    }
}

void collect_source_dynamic_array_construction_plans(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    diagnostics::DiagnosticBag& diagnostics,
    std::vector<DynamicArrayConstructionPlan>& plans
);

void collect_source_dynamic_array_construction_plans(
    syntax::StatementSyntax const& statement,
    LoweringContext const& context,
    diagnostics::DiagnosticBag& diagnostics,
    std::vector<DynamicArrayConstructionPlan>& plans
) {
    if ((statement.kind == syntax::StatementKind::let_binding ||
         statement.kind == syntax::StatementKind::var_binding) &&
        !statement.annotated_type.name.empty() &&
        is_dynamic_array_source_type(statement.annotated_type) &&
        is_dynamic_array_default_constructor(statement.expression)) {
        auto plan = plan_dynamic_array_construction(
            render_source_type_name(statement.annotated_type),
            0,
            context
        );
        if (!plan.has_value()) {
            diagnostics.error(statement.line, "source dynamic array construction could not be planned");
        } else {
            plan->owner_name = statement.name;
            plans.push_back(std::move(*plan));
        }
    }

    collect_source_dynamic_array_construction_plans(statement.expression, context, diagnostics, plans);
    collect_source_dynamic_array_construction_plans(statement.assignment_target, context, diagnostics, plans);
    for (auto const& nested_statement : statement.nested_statements) {
        collect_source_dynamic_array_construction_plans(nested_statement, context, diagnostics, plans);
    }
    for (auto const& alternate_statement : statement.alternate_statements) {
        collect_source_dynamic_array_construction_plans(alternate_statement, context, diagnostics, plans);
    }
    for (auto const& switch_case : statement.switch_cases) {
        collect_source_dynamic_array_construction_plans(switch_case.pattern, context, diagnostics, plans);
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr) {
                collect_source_dynamic_array_construction_plans(*case_statement, context, diagnostics, plans);
            }
        }
    }
}

void collect_source_dynamic_array_construction_plans(
    syntax::ExpressionSyntax const& expression,
    LoweringContext const& context,
    diagnostics::DiagnosticBag& diagnostics,
    std::vector<DynamicArrayConstructionPlan>& plans
) {
    for (auto const& argument : expression.arguments) {
        collect_source_dynamic_array_construction_plans(argument, context, diagnostics, plans);
    }
    for (auto const& nested_statement : expression.nested_statements) {
        if (nested_statement != nullptr) {
            collect_source_dynamic_array_construction_plans(*nested_statement, context, diagnostics, plans);
        }
    }
    if (expression.left != nullptr) {
        collect_source_dynamic_array_construction_plans(*expression.left, context, diagnostics, plans);
    }
    if (expression.right != nullptr) {
        collect_source_dynamic_array_construction_plans(*expression.right, context, diagnostics, plans);
    }
    if (expression.alternate != nullptr) {
        collect_source_dynamic_array_construction_plans(*expression.alternate, context, diagnostics, plans);
    }
}

void collect_source_dynamic_array_construction_plans(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    diagnostics::DiagnosticBag& diagnostics,
    std::vector<DynamicArrayConstructionPlan>& plans
) {
    auto collect_from_function = [&](syntax::FunctionSyntax const& function) {
        for (auto const& statement : function.body_statements) {
            collect_source_dynamic_array_construction_plans(statement, context, diagnostics, plans);
        }
    };
    for (auto const& function : module.functions) {
        collect_from_function(function);
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            collect_from_function(method);
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            collect_from_function(method);
        }
    }
}

void bind_dynamic_array_local_for_computed_for_collection(
    syntax::StatementSyntax const& statement,
    LoweringContext const& context,
    FunctionLoweringState& state
) {
    if ((statement.kind != syntax::StatementKind::let_binding &&
         statement.kind != syntax::StatementKind::var_binding) ||
        statement.name.empty() ||
        statement.annotated_type.name.empty() ||
        !is_dynamic_array_source_type(statement.annotated_type)) {
        return;
    }

    auto source_type_name = render_source_type_name(statement.annotated_type);
    if (!is_dynamic_array_default_constructor(statement.expression)) {
        auto initializer_source_type =
            source_type_name_for_expression(statement.expression, context, state);
        if (!initializer_source_type.has_value() || *initializer_source_type != source_type_name) {
            return;
        }
    }

    auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
        statement.name,
        source_type_name,
        context
    );
    if (!cleanup_plan.has_value()) {
        return;
    }

    auto descriptor_type = std::string {dynamic_array_descriptor_llvm_type()};
    auto descriptor_storage_name = "%" + statement.name + ".addr";
    state.source_type_names[statement.name] = std::move(source_type_name);
    state.addressable_bindings[statement.name] = AddressableBinding {
        .type = LoweredType {
            .type = descriptor_type,
            .signedness = IntegerSignedness::not_integer,
        },
        .storage = descriptor_storage_name,
    };
    cleanup_plan->descriptor_storage_name = std::move(descriptor_storage_name);
    cleanup_plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
    cleanup_plan->source_line = statement.line;
    state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
}

void seed_dynamic_array_field_cleanup_plans_for_computed_for_collection(
    std::string const& owner_name,
    std::string_view source_type_name,
    std::size_t source_line,
    LoweringContext const& context,
    FunctionLoweringState& state,
    std::size_t depth = 0
) {
    if (depth > 8) {
        return;
    }

    if (auto sequence = dynamic_sequence_source_type(source_type_name);
        sequence.has_value() && sequence->kind == DynamicSequenceKind::dynamic_array) {
        auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
            owner_name,
            std::string {source_type_name},
            context
        );
        if (cleanup_plan.has_value()) {
            auto const existing = std::find_if(
                state.dynamic_array_local_cleanup_plans.begin(),
                state.dynamic_array_local_cleanup_plans.end(),
                [&](DynamicArrayDescriptorCleanupPlan const& plan) {
                    return plan.owner_name == owner_name &&
                        plan.source_type_name == source_type_name;
                }
            );
            if (existing == state.dynamic_array_local_cleanup_plans.end()) {
                cleanup_plan->descriptor_storage_name = "%" + owner_name + ".addr";
                cleanup_plan->descriptor_storage_status =
                    DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
                cleanup_plan->source_line = source_line;
                state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
            }
        }
        return;
    }

    if (auto element_source_type = array_element_source_type_name(source_type_name)) {
        auto length = fixed_array_length_value(source_type_name);
        if (!length.has_value()) {
            return;
        }
        auto const element_count = static_cast<std::size_t>(std::stoull(*length));
        for (auto index = std::size_t {0}; index < element_count; ++index) {
            seed_dynamic_array_field_cleanup_plans_for_computed_for_collection(
                owner_name + ".element" + std::to_string(index),
                *element_source_type,
                source_line,
                context,
                state,
                depth + 1
            );
        }
        return;
    }

    auto const record = context.records.find(std::string {source_type_name});
    if (record == context.records.end()) {
        return;
    }

    for (auto const& field : record->second.fields) {
        auto field_owner_name = owner_name + "." + field.name;
        seed_dynamic_array_field_cleanup_plans_for_computed_for_collection(
            field_owner_name,
            field.source_type_name,
            source_line,
            context,
            state,
            depth + 1
        );
    }
}

void bind_annotated_aggregate_local_for_computed_for_collection(
    syntax::StatementSyntax const& statement,
    LoweringContext const& context,
    FunctionLoweringState& state
) {
    if ((statement.kind != syntax::StatementKind::let_binding &&
         statement.kind != syntax::StatementKind::var_binding) ||
        statement.name.empty() ||
        statement.annotated_type.name.empty()) {
        return;
    }

    auto source_type_name = render_source_type_name(statement.annotated_type);
    state.source_type_names[statement.name] = source_type_name;
    auto lowered_type = lowered_type_for_source_type_name(source_type_name, context);
    if (!lowered_type.has_value() || !is_aggregate_llvm_type(lowered_type->type)) {
        return;
    }

    auto storage_name = "%" + statement.name + ".addr";
    state.addressable_bindings[statement.name] = AddressableBinding {
        .type = std::move(*lowered_type),
        .storage = std::move(storage_name),
    };
    seed_dynamic_array_field_cleanup_plans_for_computed_for_collection(
        statement.name,
        source_type_name,
        statement.line,
        context,
        state
    );
}

void bind_choice_payloads_for_computed_for_collection(
    syntax::StatementSyntax const& statement,
    syntax::SwitchCaseSyntax const& switch_case,
    LoweringContext const& context,
    FunctionLoweringState& state
) {
    if (statement.kind != syntax::StatementKind::switch_statement ||
        switch_case.is_default ||
        switch_case.pattern.kind != syntax::ExpressionKind::call ||
        switch_case.pattern.left == nullptr ||
        switch_case.pattern.left->kind != syntax::ExpressionKind::name ||
        switch_case.pattern.arguments.empty()) {
        return;
    }

    auto subject_source_type = source_type_name_for_expression(statement.expression, context, state);
    if (!subject_source_type.has_value()) {
        return;
    }
    auto choice = context.choices.find(*subject_source_type);
    if (choice == context.choices.end()) {
        return;
    }

    for (auto const& variant : choice->second.variants) {
        if (variant.name != switch_case.pattern.left->text ||
            variant.payloads.size() != switch_case.pattern.arguments.size()) {
            continue;
        }

        for (auto index = std::size_t {0}; index < variant.payloads.size(); ++index) {
            auto const& argument = switch_case.pattern.arguments[index];
            if (argument.kind != syntax::ExpressionKind::name || argument.text.empty()) {
                continue;
            }
            auto const& payload = variant.payloads[index];
            auto sequence = dynamic_sequence_source_type(payload.source_type_name);
            if (!sequence.has_value() || sequence->kind != DynamicSequenceKind::dynamic_array) {
                continue;
            }

            auto cleanup_plan = plan_dynamic_array_descriptor_cleanup(
                argument.text,
                payload.source_type_name,
                context
            );
            if (!cleanup_plan.has_value()) {
                continue;
            }

            auto descriptor_storage_name = "%" + argument.text + ".addr";
            state.source_type_names[argument.text] = payload.source_type_name;
            state.addressable_bindings[argument.text] = AddressableBinding {
                .type = LoweredType {
                    .type = std::string {dynamic_array_descriptor_llvm_type()},
                    .signedness = IntegerSignedness::not_integer,
                },
                .storage = descriptor_storage_name,
            };
            cleanup_plan->descriptor_storage_name = std::move(descriptor_storage_name);
            cleanup_plan->descriptor_storage_status =
                DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
            cleanup_plan->source_line = statement.line;
            state.dynamic_array_local_cleanup_plans.push_back(std::move(*cleanup_plan));
        }
        return;
    }
}

template <typename CollectForStatement>
void collect_computed_dynamic_array_for_statements(
    syntax::StatementSyntax const& statement,
    std::string_view enclosing_function_name,
    LoweringContext const& context,
    FunctionLoweringState& state,
    CollectForStatement&& collect_for_statement
) {
    bind_annotated_aggregate_local_for_computed_for_collection(statement, context, state);
    bind_dynamic_array_local_for_computed_for_collection(statement, context, state);
    if (statement.kind == syntax::StatementKind::for_statement) {
        authorize_runtime_index_aggregate_computed_dynamic_array_cleanup(
            statement.expression,
            context,
            state
        );
        collect_for_statement(statement, enclosing_function_name, context, state);
    }

    for (auto const& nested_statement : statement.nested_statements) {
        collect_computed_dynamic_array_for_statements(
            nested_statement,
            enclosing_function_name,
            context,
            state,
            collect_for_statement
        );
    }
    for (auto const& alternate_statement : statement.alternate_statements) {
        collect_computed_dynamic_array_for_statements(
            alternate_statement,
            enclosing_function_name,
            context,
            state,
            collect_for_statement
        );
    }
    for (auto const& switch_case : statement.switch_cases) {
        bind_choice_payloads_for_computed_for_collection(statement, switch_case, context, state);
        for (auto const& case_statement : switch_case.statements) {
            if (case_statement != nullptr) {
                collect_computed_dynamic_array_for_statements(
                    *case_statement,
                    enclosing_function_name,
                    context,
                    state,
                    collect_for_statement
                );
            }
        }
    }
}

template <typename CollectForStatement>
void collect_computed_dynamic_array_for_function(
    syntax::FunctionSyntax const& function,
    LoweringContext const& context,
    CollectForStatement&& collect_for_statement
) {
    auto state = FunctionLoweringState {};
    for (auto const& parameter : function.parameters) {
        if (!parameter.name.empty() && !parameter.type.name.empty()) {
            state.source_type_names[parameter.name] = render_source_type_name(parameter.type);
        }
    }
    for (auto const& statement : function.body_statements) {
        collect_computed_dynamic_array_for_statements(
            statement,
            function.name,
            context,
            state,
            collect_for_statement
        );
    }
}

template <typename CollectForStatement>
void collect_computed_dynamic_array_for_module(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    CollectForStatement&& collect_for_statement
) {
    for (auto const& function : module.functions) {
        collect_computed_dynamic_array_for_function(function, context, collect_for_statement);
    }
    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            collect_computed_dynamic_array_for_function(method, context, collect_for_statement);
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            collect_computed_dynamic_array_for_function(method, context, collect_for_statement);
        }
    }
}

void append_if_present(std::ostringstream& output, std::string_view label, std::string const& value) {
    if (!value.empty()) {
        output << ' ' << label << ' ' << value;
    }
}

void append_computed_dynamic_array_for_metadata_prefix(
    std::ostringstream& output,
    std::string_view report_name,
    std::string const& enclosing_function_name,
    std::size_t source_line,
    std::string const& source_type_name,
    std::string const& element_source_type_name,
    std::string const& cleanup_owner_name
) {
    output << "computed DynamicArray for " << report_name;
    append_if_present(output, "function", enclosing_function_name);
    if (source_line != 0) {
        output << " line " << source_line;
    }
    append_if_present(output, "source", source_type_name);
    append_if_present(output, "element", element_source_type_name);
    append_if_present(output, "owner", cleanup_owner_name);
}

template <typename Metadata, typename FormatMetadata>
auto format_computed_dynamic_array_for_metadata_report(
    std::vector<Metadata> const& metadata,
    FormatMetadata&& format_metadata
) -> std::vector<std::string> {
    auto lines = std::vector<std::string> {};
    lines.reserve(metadata.size());
    for (auto const& item : metadata) {
        lines.push_back(format_metadata(item));
    }
    return lines;
}

template <typename Metadata>
void append_rendered_ir(std::vector<std::string>& output, std::vector<Metadata> const& metadata) {
    for (auto const& item : metadata) {
        output.insert(output.end(), item.rendered_ir.begin(), item.rendered_ir.end());
    }
}

auto render_computed_dynamic_array_for_production_sequence_module_comments(
    std::vector<ComputedDynamicArrayForProductionSequenceMetadata> const& sequences
) -> std::vector<std::string> {
    auto lines = std::vector<std::string> {};
    for (auto const& sequence : sequences) {
        auto report = std::ostringstream {};
        append_computed_dynamic_array_for_metadata_prefix(
            report,
            "production sequence",
            sequence.enclosing_function_name,
            sequence.source_line,
            sequence.source_type_name,
            sequence.element_source_type_name,
            sequence.cleanup_owner_name
        );
        report << " snippets " << sequence.rendered_ir.size();
        report << " (metadata only)";
        lines.push_back("; " + report.str() + "\n");
        for (auto const& snippet : sequence.rendered_ir) {
            lines.push_back("; " + snippet);
        }
    }
    return lines;
}

auto collect_computed_dynamic_array_for_descriptor_renders(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForDescriptorRenderMetadata> {
    auto renders = std::vector<ComputedDynamicArrayForDescriptorRenderMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&renders](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_descriptor_render(
                statement.expression,
                lowering_context,
                state
            );
            if (plan.kind ==
                    ComputedDynamicArrayIterableDescriptorRenderPlanKind::descriptor_render_planned &&
                plan.descriptor_load_planned &&
                plan.data_projection_planned &&
                plan.length_projection_planned &&
                plan.capacity_projection_planned) {
                renders.push_back(ComputedDynamicArrayForDescriptorRenderMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .descriptor_storage_name = plan.descriptor_storage_name,
                    .descriptor_value_name = plan.descriptor_value_name,
                    .data_pointer_name = plan.data_pointer_name,
                    .length_name = plan.length_name,
                    .capacity_name = plan.capacity_name,
                    .rendered_ir = plan.rendered_ir,
                });
            }
        }
    );
    return renders;
}

auto collect_computed_dynamic_array_for_loop_control_renders(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForLoopControlRenderMetadata> {
    auto renders = std::vector<ComputedDynamicArrayForLoopControlRenderMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&renders](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_loop_control_render(
                statement.expression,
                lowering_context,
                state
            );
            if (plan.kind ==
                    ComputedDynamicArrayIterableLoopControlRenderPlanKind::loop_control_render_planned &&
                plan.entry_branch_planned &&
                plan.index_phi_planned &&
                plan.bounds_check_planned &&
                plan.conditional_branch_planned) {
                renders.push_back(ComputedDynamicArrayForLoopControlRenderMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .condition_block_name = plan.condition_block_name,
                    .body_block_name = plan.body_block_name,
                    .continue_block_name = plan.continue_block_name,
                    .exit_block_name = plan.exit_block_name,
                    .index_name = plan.index_name,
                    .next_index_name = plan.next_index_name,
                    .bounds_check_name = plan.bounds_check_name,
                    .rendered_ir = plan.rendered_ir,
                });
            }
        }
    );
    return renders;
}

auto collect_computed_dynamic_array_for_element_address_renders(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForElementAddressRenderMetadata> {
    auto renders = std::vector<ComputedDynamicArrayForElementAddressRenderMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&renders](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_element_address_render(
                statement.expression,
                lowering_context,
                state
            );
            if (plan.kind ==
                    ComputedDynamicArrayIterableElementAddressRenderPlanKind::element_address_render_planned &&
                plan.data_pointer_available &&
                plan.index_available &&
                plan.element_address_planned) {
                renders.push_back(ComputedDynamicArrayForElementAddressRenderMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .element_llvm_type_name = plan.element_llvm_type_name,
                    .data_pointer_name = plan.data_pointer_name,
                    .index_name = plan.index_name,
                    .element_address_name = plan.element_address_name,
                    .rendered_ir = plan.rendered_ir,
                });
            }
        }
    );
    return renders;
}

auto collect_computed_dynamic_array_for_element_load_renders(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForElementLoadRenderMetadata> {
    auto renders = std::vector<ComputedDynamicArrayForElementLoadRenderMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&renders](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_element_load_render(
                statement.expression,
                lowering_context,
                state
            );
            if (plan.kind ==
                    ComputedDynamicArrayIterableElementLoadRenderPlanKind::element_load_render_planned &&
                plan.element_address_available &&
                plan.item_value_planned) {
                renders.push_back(ComputedDynamicArrayForElementLoadRenderMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .element_llvm_type_name = plan.element_llvm_type_name,
                    .element_address_name = plan.element_address_name,
                    .item_value_name = plan.item_value_name,
                    .rendered_ir = plan.rendered_ir,
                });
            }
        }
    );
    return renders;
}

auto collect_computed_dynamic_array_for_loop_continue_renders(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForLoopContinueRenderMetadata> {
    auto renders = std::vector<ComputedDynamicArrayForLoopContinueRenderMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&renders](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_loop_continue_render(
                statement.expression,
                lowering_context,
                state
            );
            if (plan.kind ==
                    ComputedDynamicArrayIterableLoopContinueRenderPlanKind::loop_continue_render_planned &&
                plan.continue_block_planned &&
                plan.next_index_planned &&
                plan.backedge_branch_planned) {
                renders.push_back(ComputedDynamicArrayForLoopContinueRenderMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .continue_block_name = plan.continue_block_name,
                    .condition_block_name = plan.condition_block_name,
                    .index_name = plan.index_name,
                    .next_index_name = plan.next_index_name,
                    .rendered_ir = plan.rendered_ir,
                });
            }
        }
    );
    return renders;
}

auto collect_computed_dynamic_array_for_loop_render_sequences(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForLoopRenderSequenceMetadata> {
    auto sequences = std::vector<ComputedDynamicArrayForLoopRenderSequenceMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&sequences](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_loop_render_sequence(
                statement.expression,
                lowering_context,
                state
            );
            if (plan.kind ==
                    ComputedDynamicArrayIterableLoopRenderSequencePlanKind::loop_render_sequence_planned &&
                plan.descriptor_render_planned &&
                plan.loop_control_render_planned &&
                plan.body_block_planned &&
                plan.element_address_render_planned &&
                plan.element_load_render_planned &&
                plan.loop_continue_render_planned) {
                sequences.push_back(ComputedDynamicArrayForLoopRenderSequenceMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .body_block_name = plan.body_block_name,
                    .rendered_ir = plan.rendered_ir,
                });
            }
        }
    );
    return sequences;
}

auto collect_computed_dynamic_array_for_loop_exit_cleanups(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForLoopExitCleanupMetadata> {
    auto cleanups = std::vector<ComputedDynamicArrayForLoopExitCleanupMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&cleanups](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_loop_exit_cleanup(
                statement.expression,
                lowering_context,
                state
            );
            if (plan.kind ==
                    ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_exit_cleanup_planned &&
                plan.exit_block_planned &&
                plan.cleanup_resumption_planned &&
                !plan.cleanup_resumption_operation_name.empty()) {
                cleanups.push_back(ComputedDynamicArrayForLoopExitCleanupMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .exit_block_name = plan.exit_block_name,
                    .loop_entry_cleanup_owner_name = plan.loop_entry_cleanup_owner_name,
                    .loop_exit_cleanup_owner_name = plan.loop_exit_cleanup_owner_name,
                    .cleanup_resumption_operation_name = plan.cleanup_resumption_operation_name,
                    .rendered_ir = plan.rendered_ir,
                });
            }
        }
    );
    return cleanups;
}

auto collect_computed_dynamic_array_for_cleanup_transitions(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForCleanupTransitionMetadata> {
    auto transitions = std::vector<ComputedDynamicArrayForCleanupTransitionMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&transitions](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto plan = plan_computed_dynamic_array_iterable_loop_exit_cleanup(
                statement.expression,
                lowering_context,
                state
            );
            auto const& cleanup_sequence_plan = plan.loop_render_sequence_plan.loop_continue_render_plan
                .element_load_render_plan.element_address_render_plan.loop_control_render_plan
                .descriptor_render_plan.cleanup_sequence_plan;
            if (plan.kind ==
                    ComputedDynamicArrayIterableLoopExitCleanupPlanKind::loop_exit_cleanup_planned &&
                plan.cleanup_resumption_planned &&
                !cleanup_sequence_plan.cleanup_owner_name.empty() &&
                !cleanup_sequence_plan.loop_entry_cleanup_owner_name.empty() &&
                !cleanup_sequence_plan.loop_entry_cleanup_operation_name.empty() &&
                !plan.cleanup_resumption_operation_name.empty()) {
                transitions.push_back(ComputedDynamicArrayForCleanupTransitionMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = plan.cleanup_owner_name,
                    .source_type_name = plan.source_type_name,
                    .element_source_type_name = plan.element_source_type_name,
                    .acquisition_source_owner_name = cleanup_sequence_plan.cleanup_owner_name,
                    .acquisition_target_owner_name = cleanup_sequence_plan.loop_entry_cleanup_owner_name,
                    .acquisition_operation_name = cleanup_sequence_plan.loop_entry_cleanup_operation_name,
                    .resumption_source_owner_name = plan.loop_entry_cleanup_owner_name,
                    .resumption_target_owner_name = plan.loop_exit_cleanup_owner_name,
                    .resumption_operation_name = plan.cleanup_resumption_operation_name,
                });
            }
        }
    );
    return transitions;
}

auto collect_computed_dynamic_array_for_production_emission_gates(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    LlvmIrEmissionOptions const& options
) -> std::vector<ComputedDynamicArrayForProductionEmissionGateMetadata> {
    auto gates = std::vector<ComputedDynamicArrayForProductionEmissionGateMetadata> {};
    auto const insertion_capability =
        computed_dynamic_array_cleanup_call_insertion_capability(options);
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&gates, insertion_capability](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto gate = plan_computed_dynamic_array_iterable_production_emission_gate(
                statement.expression,
                lowering_context,
                state
            );
            if (computed_dynamic_array_iterable_production_emission_gate_ready(gate)) {
                gates.push_back(ComputedDynamicArrayForProductionEmissionGateMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = gate.cleanup_owner_name,
                    .source_type_name = gate.source_type_name,
                    .element_source_type_name = gate.element_source_type_name,
                    .rendered_ir = gate.rendered_ir,
                    .ownership_ready = gate.ownership_ready,
                    .loop_render_ready = gate.loop_render_ready,
                    .loop_cleanup_ownership_ready = gate.loop_cleanup_ownership_ready,
                    .function_cleanup_resumption_ready = gate.function_cleanup_resumption_ready,
                    .exit_cleanup_ready = gate.exit_cleanup_ready,
                    .production_sequence_render_planned = gate.production_sequence_render_planned,
                    .production_emission_mutation_allowed =
                        gate.production_emission_mutation_allowed &&
                        insertion_capability.enabled,
                    .production_emission_enabled = insertion_capability.enabled,
                });
            }
        }
    );
    return gates;
}

auto collect_computed_dynamic_array_for_production_sequences(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context
) -> std::vector<ComputedDynamicArrayForProductionSequenceMetadata> {
    auto sequences = std::vector<ComputedDynamicArrayForProductionSequenceMetadata> {};
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&sequences](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto gate = plan_computed_dynamic_array_iterable_production_emission_gate(
                statement.expression,
                lowering_context,
                state
            );
            if (computed_dynamic_array_iterable_production_emission_gate_ready(gate)) {
                sequences.push_back(ComputedDynamicArrayForProductionSequenceMetadata {
                    .enclosing_function_name = std::string {enclosing_function_name},
                    .source_line = statement.line,
                    .cleanup_owner_name = gate.cleanup_owner_name,
                    .source_type_name = gate.source_type_name,
                    .element_source_type_name = gate.element_source_type_name,
                    .rendered_ir = gate.rendered_ir,
                });
            }
        }
    );
    return sequences;
}

auto collect_computed_dynamic_array_for_consumed_cleanup_descriptors(
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    LlvmIrEmissionOptions const& options
) -> std::vector<ComputedDynamicArrayForConsumedCleanupDescriptorMetadata> {
    auto descriptors = std::vector<ComputedDynamicArrayForConsumedCleanupDescriptorMetadata> {};
    auto const insertion_capability =
        computed_dynamic_array_cleanup_call_insertion_capability(options);
    auto const production_computed_cleanup_emission_enabled =
        options.enable_computed_dynamic_array_consumed_cleanup_descriptor_collection &&
        insertion_capability.enabled;
    if (!production_computed_cleanup_emission_enabled) {
        return descriptors;
    }
    collect_computed_dynamic_array_for_module(
        module,
        context,
        [&descriptors](
            syntax::StatementSyntax const& statement,
            std::string_view enclosing_function_name,
            LoweringContext const& lowering_context,
            FunctionLoweringState& state
        ) {
            auto gate = plan_computed_dynamic_array_iterable_production_emission_gate(
                statement.expression,
                lowering_context,
                state
            );
            if (!computed_dynamic_array_iterable_production_emission_gate_ready(gate)) {
                return;
            }
            auto const& descriptor_plan = gate.loop_exit_cleanup_plan.loop_render_sequence_plan
                .loop_continue_render_plan.element_load_render_plan.element_address_render_plan
                .loop_control_render_plan.descriptor_render_plan;
            auto finalization_plan = plan_consumed_descriptor_finalization(
                gate.cleanup_owner_name,
                descriptor_plan.descriptor_storage_name,
                gate.loop_exit_cleanup_plan.cleanup_resumption_operation_name
            );
            auto const finalization_readiness = plan_consumed_descriptor_finalization_readiness(finalization_plan);
            if (!finalization_readiness.ready) {
                return;
            }
            descriptors.push_back(ComputedDynamicArrayForConsumedCleanupDescriptorMetadata {
                .enclosing_function_name = std::string {enclosing_function_name},
                .source_line = statement.line,
                .source_type_name = gate.source_type_name,
                .element_source_type_name = gate.element_source_type_name,
                .finalization_plan = std::move(finalization_plan),
            });
        }
    );
    return descriptors;
}

auto collect_dynamic_array_runtime_operations(
    LlvmIrEmissionOptions const& options,
    syntax::ModuleSyntax const& module,
    LoweringContext const& context,
    diagnostics::DiagnosticBag& diagnostics,
    std::vector<DynamicArrayConstructionPlan>& plans
) -> std::vector<DynamicArrayRuntimeOperation> {
    auto operations = std::vector<DynamicArrayRuntimeOperation> {};
    auto const source_plan_offset = plans.size();
    if (options.enable_dynamic_array_construction_lowering) {
        collect_source_dynamic_array_construction_plans(module, context, diagnostics, plans);
        for (auto index = source_plan_offset; index < plans.size(); ++index) {
            operations.push_back(plans[index].operation);
        }
        if (options.enable_dynamic_array_index_lowering &&
            source_plan_offset < plans.size() &&
            has_dynamic_array_index_read(module, context)) {
            push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::bounds_failed);
        }
    }
    if (options.enable_dynamic_array_append_lowering && has_dynamic_array_append_call(module, context)) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::grow);
    }
    if (source_plan_offset < plans.size() &&
        (dynamic_array_cleanup_emission_enabled(options) || runtime_indexed_member_cleanup_rewrite_enabled(options))) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::deallocate);
    }
    if (options.enable_dynamic_array_index_lowering && has_dynamic_array_index_read(module, context)) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::bounds_failed);
    }
    if (has_runtime_fixed_array_index_read(module, context)) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::bounds_failed);
    }
    if (dynamic_array_parameter_descriptors_enabled(options) &&
        dynamic_array_cleanup_emission_enabled(options) &&
        has_lowerable_dynamic_array_parameter(module, options)) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::deallocate);
    }
    if (dynamic_array_cleanup_emission_enabled(options) &&
        (has_dynamic_array_choice_payload(module) ||
         has_dynamic_array_choice_payload(options.imported_choice_declarations))) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::deallocate);
    }
    if (
        options.enable_computed_dynamic_array_consumed_cleanup_descriptor_collection &&
        computed_dynamic_array_cleanup_call_insertion_capability(options).enabled &&
        !collect_computed_dynamic_array_for_production_sequences(module, context).empty()
    ) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::deallocate);
    }
    if (has_view_index_read(module, context)) {
        push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::bounds_failed);
    }
    for (auto const& request : options.fixture_dynamic_array_construction_requests) {
        auto plan = plan_dynamic_array_construction(
            request.source_type_name,
            request.initial_capacity,
            context
        );
        if (!plan.has_value()) {
            diagnostics.error(1, "test-only dynamic array construction request could not be planned");
            continue;
        }
        plan->owner_name = request.owner_name;
        push_dynamic_array_runtime_operation_once(operations, plan->operation);
        if (options.test_only_render_dynamic_array_grow_calls ||
            options.test_only_render_dynamic_array_grow_sequences ||
            options.test_only_render_dynamic_array_append_with_grow_sequences) {
            push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::grow);
        }
        if (options.test_only_render_dynamic_array_deallocation_calls ||
            options.test_only_render_dynamic_array_cleanup_sequences) {
            push_dynamic_array_runtime_operation_once(operations, DynamicArrayRuntimeOperation::deallocate);
        }
        plans.push_back(std::move(*plan));
    }
    return operations;
}

auto dynamic_array_cleanup_symbol_name(std::size_t ordinal) -> std::string {
    auto output = std::ostringstream {};
    output << "__orison_dynamic_array_cleanup." << ordinal;
    return output.str();
}

auto dynamic_array_element_owned_cleanup_action(
    DynamicArrayConstructionPlan const& plan,
    std::size_t ordinal,
    std::string_view owner_name,
    std::string_view package_name
) -> OwnedCleanupAction {
    auto capture_name = !owner_name.empty()
        ? std::string {owner_name} + ".element"
        : "dynamic_array" + std::to_string(ordinal) + ".element";
    return OwnedCleanupAction {
        .capture_name = std::move(capture_name),
        .source_type_name = plan.element_source_type_name,
        .symbol_name = semantics::owned_cleanup_abi_symbol_name(package_name, plan.element_source_type_name),
        .field_index = ordinal,
    };
}

auto dynamic_array_element_owned_cleanup(
    DynamicArrayConstructionPlan const& plan,
    std::size_t ordinal,
    std::string_view owner_name,
    std::string_view package_name
) -> std::optional<ConcurrencyDropCleanupPlan> {
    if (is_scalar_or_nonowning_source_type(plan.element_source_type_name)) {
        return std::nullopt;
    }

    auto cleanup = ConcurrencyDropCleanupPlan {
        .cleanup_symbol_name = dynamic_array_cleanup_symbol_name(ordinal),
        .requires_semantic_authorization = true,
    };
    cleanup.actions.push_back(dynamic_array_element_owned_cleanup_action(
        plan,
        ordinal,
        owner_name,
        package_name
    ));
    return cleanup;
}

auto collect_dynamic_array_element_owned_cleanups(
    std::vector<DynamicArrayConstructionPlan> const& plans,
    std::vector<FixtureDynamicArrayConstructionRequest> const& requests,
    std::string_view package_name
) -> std::vector<ConcurrencyDropCleanupPlan> {
    auto cleanups = std::vector<ConcurrencyDropCleanupPlan> {};
    for (auto index = std::size_t {0}; index < plans.size(); ++index) {
        auto owner_name = index < requests.size() && !requests[index].owner_name.empty()
            ? std::string_view {requests[index].owner_name}
            : std::string_view {plans[index].owner_name};
        auto cleanup = dynamic_array_element_owned_cleanup(plans[index], index, owner_name, package_name);
        if (cleanup.has_value()) {
            cleanups.push_back(std::move(*cleanup));
        }
    }
    return cleanups;
}

void append_function_emission_reports(
    LlvmIrEmissionResult& result,
    FunctionEmissionResult const& function_emission,
    std::string_view package_name
) {
    result.generated_module_symbols.insert(
        result.generated_module_symbols.end(),
        function_emission.generated_module_symbols.begin(),
        function_emission.generated_module_symbols.end()
    );
    result.runtime_indexed_cleanup_audit_lines.insert(
        result.runtime_indexed_cleanup_audit_lines.end(),
        function_emission.runtime_indexed_cleanup_audit_lines.begin(),
        function_emission.runtime_indexed_cleanup_audit_lines.end()
    );
    result.runtime_indexed_cleanup_capabilities.insert(
        result.runtime_indexed_cleanup_capabilities.end(),
        function_emission.runtime_indexed_cleanup_capabilities.begin(),
        function_emission.runtime_indexed_cleanup_capabilities.end()
    );
    result.runtime_indexed_member_cleanup_emission_gates.insert(
        result.runtime_indexed_member_cleanup_emission_gates.end(),
        function_emission.runtime_indexed_member_cleanup_emission_gates.begin(),
        function_emission.runtime_indexed_member_cleanup_emission_gates.end()
    );
    result.runtime_indexed_member_cleanup_ir_insertion_plans.insert(
        result.runtime_indexed_member_cleanup_ir_insertion_plans.end(),
        function_emission.runtime_indexed_member_cleanup_ir_insertion_plans.begin(),
        function_emission.runtime_indexed_member_cleanup_ir_insertion_plans.end()
    );
    result.runtime_indexed_member_cleanup_ir_composition_plans.insert(
        result.runtime_indexed_member_cleanup_ir_composition_plans.end(),
        function_emission.runtime_indexed_member_cleanup_ir_composition_plans.begin(),
        function_emission.runtime_indexed_member_cleanup_ir_composition_plans.end()
    );
    result.runtime_indexed_member_cleanup_cfg_slices.insert(
        result.runtime_indexed_member_cleanup_cfg_slices.end(),
        function_emission.runtime_indexed_member_cleanup_cfg_slices.begin(),
        function_emission.runtime_indexed_member_cleanup_cfg_slices.end()
    );
    result.runtime_indexed_member_cleanup_function_rewrite_candidates.insert(
        result.runtime_indexed_member_cleanup_function_rewrite_candidates.end(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_candidates.begin(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_candidates.end()
    );
    result.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans.insert(
        result.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans.end(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans.begin(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans.end()
    );
    result.runtime_indexed_member_cleanup_function_rewrite_edit_script_validations.insert(
        result.runtime_indexed_member_cleanup_function_rewrite_edit_script_validations.end(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_edit_script_validations.begin(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_edit_script_validations.end()
    );
    result.runtime_indexed_member_cleanup_function_rewrite_staged_apply_plans.insert(
        result.runtime_indexed_member_cleanup_function_rewrite_staged_apply_plans.end(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_staged_apply_plans.begin(),
        function_emission.runtime_indexed_member_cleanup_function_rewrite_staged_apply_plans.end()
    );
    result.runtime_indexed_member_cleanup_module_mutation_gates.insert(
        result.runtime_indexed_member_cleanup_module_mutation_gates.end(),
        function_emission.runtime_indexed_member_cleanup_module_mutation_gates.begin(),
        function_emission.runtime_indexed_member_cleanup_module_mutation_gates.end()
    );
    result.runtime_indexed_member_cleanup_production_readiness.insert(
        result.runtime_indexed_member_cleanup_production_readiness.end(),
        function_emission.runtime_indexed_member_cleanup_production_readiness.begin(),
        function_emission.runtime_indexed_member_cleanup_production_readiness.end()
    );
    result.runtime_indexed_member_cleanup_promotion_checklists.insert(
        result.runtime_indexed_member_cleanup_promotion_checklists.end(),
        function_emission.runtime_indexed_member_cleanup_promotion_checklists.begin(),
        function_emission.runtime_indexed_member_cleanup_promotion_checklists.end()
    );
    result.runtime_indexed_member_cleanup_promotion_seams.insert(
        result.runtime_indexed_member_cleanup_promotion_seams.end(),
        function_emission.runtime_indexed_member_cleanup_promotion_seams.begin(),
        function_emission.runtime_indexed_member_cleanup_promotion_seams.end()
    );
    result.runtime_indexed_member_cleanup_typed_promotion_gates.insert(
        result.runtime_indexed_member_cleanup_typed_promotion_gates.end(),
        function_emission.runtime_indexed_member_cleanup_typed_promotion_gates.begin(),
        function_emission.runtime_indexed_member_cleanup_typed_promotion_gates.end()
    );
    result.runtime_indexed_member_cleanup_mutation_operation_plans.insert(
        result.runtime_indexed_member_cleanup_mutation_operation_plans.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_operation_plans.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_operation_plans.end()
    );
    result.runtime_indexed_member_cleanup_mutation_operation_validations.insert(
        result.runtime_indexed_member_cleanup_mutation_operation_validations.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_operation_validations.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_operation_validations.end()
    );
    result.runtime_indexed_member_cleanup_mutation_conflict_detections.insert(
        result.runtime_indexed_member_cleanup_mutation_conflict_detections.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_conflict_detections.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_conflict_detections.end()
    );
    result.runtime_indexed_member_cleanup_mutation_apply_authorizations.insert(
        result.runtime_indexed_member_cleanup_mutation_apply_authorizations.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_apply_authorizations.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_apply_authorizations.end()
    );
    result.runtime_indexed_member_cleanup_mutation_apply_previews.insert(
        result.runtime_indexed_member_cleanup_mutation_apply_previews.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_apply_previews.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_apply_previews.end()
    );
    result.runtime_indexed_member_cleanup_mutation_post_apply_verifications.insert(
        result.runtime_indexed_member_cleanup_mutation_post_apply_verifications.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_post_apply_verifications.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_post_apply_verifications.end()
    );
    result.runtime_indexed_member_cleanup_mutation_promotion_summaries.insert(
        result.runtime_indexed_member_cleanup_mutation_promotion_summaries.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_promotion_summaries.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_promotion_summaries.end()
    );
    result.runtime_indexed_member_cleanup_mutation_production_readiness.insert(
        result.runtime_indexed_member_cleanup_mutation_production_readiness.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_production_readiness.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_production_readiness.end()
    );
    result.runtime_indexed_member_cleanup_mutation_readiness_verdicts.insert(
        result.runtime_indexed_member_cleanup_mutation_readiness_verdicts.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_readiness_verdicts.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_readiness_verdicts.end()
    );
    result.runtime_indexed_member_cleanup_mutation_rewrite_authorizations.insert(
        result.runtime_indexed_member_cleanup_mutation_rewrite_authorizations.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_authorizations.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_authorizations.end()
    );
    result.runtime_indexed_member_cleanup_mutation_rewrite_execution_plans.insert(
        result.runtime_indexed_member_cleanup_mutation_rewrite_execution_plans.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_execution_plans.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_execution_plans.end()
    );
    result.runtime_indexed_member_cleanup_mutation_rewrite_execution_verdicts.insert(
        result.runtime_indexed_member_cleanup_mutation_rewrite_execution_verdicts.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_execution_verdicts.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_execution_verdicts.end()
    );
    result.runtime_indexed_member_cleanup_mutation_rewrite_promotion_statuses.insert(
        result.runtime_indexed_member_cleanup_mutation_rewrite_promotion_statuses.end(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_promotion_statuses.begin(),
        function_emission.runtime_indexed_member_cleanup_mutation_rewrite_promotion_statuses.end()
    );
    for (auto plan : function_emission.runtime_indexed_cleanup_emission_plans) {
        plan.ir_plan.owned_cleanup_callee_name = semantics::owned_cleanup_abi_symbol_name(
            package_name,
            plan.element_source_type_name
        );
        plan.gated_ir_slice_lines = render_runtime_indexed_cleanup_ir_plan(plan.ir_plan);
        plan.function_symbol_name = function_emission.function_symbol_name;
        plan.function_insertion_block_name = plan.ir_plan.entry_block_name;
        if (plan.ir_plan.descriptor_owner_ready) {
            plan.function_predecessor_block_name = function_emission.final_block_name;
        } else if (plan.function_predecessor_block_name.empty()) {
            plan.function_predecessor_block_name = function_emission.final_block_name;
        }
        plan.function_continuation_block_name = plan.ir_plan.exit_block_name;
        plan.function_insertion_target_known =
            !plan.function_symbol_name.empty() &&
            !plan.function_insertion_block_name.empty() &&
            !plan.function_predecessor_block_name.empty() &&
            !plan.function_continuation_block_name.empty();
        plan.function_insertion_planned =
            plan.ir_plan.complete && plan.function_insertion_target_known;
        result.runtime_indexed_cleanup_emission_plans.push_back(std::move(plan));
    }
    result.emitted_dynamic_array_cleanup_obligations.reserve(
        result.emitted_dynamic_array_cleanup_obligations.size() +
        function_emission.emitted_dynamic_array_cleanup_obligations.size()
    );
    for (auto const& obligation : function_emission.emitted_dynamic_array_cleanup_obligations) {
        result.emitted_dynamic_array_cleanup_obligations.push_back(
            DynamicArrayCleanupObligationRecord {
                .function_symbol_name = function_emission.function_symbol_name,
                .obligation = obligation,
            }
        );
    }
    result.emitted_dynamic_array_cleanup_sequence_plans.reserve(
        result.emitted_dynamic_array_cleanup_sequence_plans.size() +
        function_emission.emitted_dynamic_array_cleanup_sequence_plans.size()
    );
    for (auto const& plan : function_emission.emitted_dynamic_array_cleanup_sequence_plans) {
        result.emitted_dynamic_array_cleanup_sequence_plans.push_back(
            DynamicArrayCleanupSequencePlanRecord {
                .function_symbol_name = function_emission.function_symbol_name,
                .plan = plan,
            }
        );
    }
    result.emitted_dynamic_array_cleanup_sequence_verifications.reserve(
        result.emitted_dynamic_array_cleanup_sequence_verifications.size() +
        function_emission.emitted_dynamic_array_cleanup_sequence_verifications.size()
    );
    for (auto const& verification : function_emission.emitted_dynamic_array_cleanup_sequence_verifications) {
        result.emitted_dynamic_array_cleanup_sequence_verifications.push_back(
            DynamicArrayCleanupSequenceVerificationRecord {
                .function_symbol_name = function_emission.function_symbol_name,
                .verification = verification,
            }
        );
    }
    result.emitted_dynamic_array_cleanup_emission_capabilities.reserve(
        result.emitted_dynamic_array_cleanup_emission_capabilities.size() +
        function_emission.emitted_dynamic_array_cleanup_emission_capabilities.size()
    );
    for (auto const& capability : function_emission.emitted_dynamic_array_cleanup_emission_capabilities) {
        result.emitted_dynamic_array_cleanup_emission_capabilities.push_back(
            DynamicArrayCleanupEmissionCapabilityRecord {
                .function_symbol_name = function_emission.function_symbol_name,
                .capability = capability,
            }
        );
    }
    result.aggregate_projection_access_plans.reserve(
        result.aggregate_projection_access_plans.size() +
        function_emission.aggregate_projection_access_plans.size()
    );
    for (auto const& plan : function_emission.aggregate_projection_access_plans) {
        result.aggregate_projection_access_plans.push_back(AggregateProjectionAccessPlanRecord {
            .function_symbol_name = function_emission.function_symbol_name,
            .plan = plan,
        });
    }
    result.computed_dynamic_array_inserted_cleanup_handoffs.insert(
        result.computed_dynamic_array_inserted_cleanup_handoffs.end(),
        function_emission.computed_dynamic_array_inserted_cleanup_handoffs.begin(),
        function_emission.computed_dynamic_array_inserted_cleanup_handoffs.end()
    );
    result.computed_dynamic_array_cleanup_call_operands.insert(
        result.computed_dynamic_array_cleanup_call_operands.end(),
        function_emission.computed_dynamic_array_cleanup_call_operands.begin(),
        function_emission.computed_dynamic_array_cleanup_call_operands.end()
    );
    result.consumed_descriptor_finalization_plans.insert(
        result.consumed_descriptor_finalization_plans.end(),
        function_emission.consumed_descriptor_finalization_plans.begin(),
        function_emission.consumed_descriptor_finalization_plans.end()
    );
}

auto collect_dynamic_array_descriptor_cleanup_plans(
    syntax::ModuleSyntax const& module,
    semantics::SemanticAnalysisResult const& semantic_result,
    LoweringContext const& context,
    LlvmIrEmissionOptions const& options,
    diagnostics::DiagnosticBag& diagnostics
) -> std::vector<DynamicArrayDescriptorCleanupPlan> {
    auto plans = std::vector<DynamicArrayDescriptorCleanupPlan> {};
    plans.reserve(semantic_result.semantic_module.dynamic_array_descriptors.size());
    for (auto const& descriptor : semantic_result.semantic_module.dynamic_array_descriptors) {
        auto plan = plan_dynamic_array_descriptor_cleanup(
            descriptor.owner_name,
            descriptor.source_type_name,
            context
        );
        if (!plan.has_value()) {
            continue;
        }
        if (has_bound_dynamic_array_parameter_descriptor(descriptor, module, context)) {
            plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::bound_parameter_descriptor;
        } else if (dynamic_array_parameter_descriptor_audit_bindings_enabled(options) &&
            has_dynamic_array_parameter_descriptor_origin(descriptor, module)) {
            plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::audit_parameter_descriptor;
        } else if (has_dynamic_array_local_constructor_origin(descriptor, module)) {
            plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
        } else if (descriptor.binding_kind == semantics::DynamicArrayDescriptorBindingKind::returned_binding) {
            plan->descriptor_storage_status = DynamicArrayDescriptorStorageStatus::lowered_local_descriptor;
        }
        plan->source_line = descriptor.line;
        plans.push_back(std::move(*plan));
    }
    return plans;
}

auto matching_dynamic_array_descriptor_cleanup_plan(
    semantics::SemanticDynamicArrayDescriptorSummary const& descriptor,
    std::vector<DynamicArrayDescriptorCleanupPlan> const& cleanup_plans
) -> DynamicArrayDescriptorCleanupPlan const* {
    auto const match = std::find_if(
        cleanup_plans.begin(),
        cleanup_plans.end(),
        [&](DynamicArrayDescriptorCleanupPlan const& cleanup_plan) {
            return cleanup_plan.owner_name == descriptor.owner_name &&
                cleanup_plan.source_type_name == descriptor.source_type_name &&
                cleanup_plan.element_source_type_name == descriptor.element_source_type_name;
        }
    );
    return match == cleanup_plans.end() ? nullptr : &*match;
}

auto collect_dynamic_array_descriptor_lifetime_plans(
    semantics::SemanticAnalysisResult const& semantic_result,
    std::vector<DynamicArrayDescriptorCleanupPlan> const& cleanup_plans
) -> std::vector<DynamicArrayDescriptorLifetimePlan> {
    auto plans = std::vector<DynamicArrayDescriptorLifetimePlan> {};
    plans.reserve(semantic_result.semantic_module.dynamic_array_descriptors.size());
    for (auto const& descriptor : semantic_result.semantic_module.dynamic_array_descriptors) {
        plans.push_back(
            plan_dynamic_array_descriptor_lifetime(
                descriptor,
                matching_dynamic_array_descriptor_cleanup_plan(descriptor, cleanup_plans)
            )
        );
    }
    return plans;
}

void add_dynamic_array_owned_cleanup_declarations(
    LlvmIrEmissionOptions const& options,
    std::vector<OwnedCleanupDeclaration>& declarations,
    std::vector<OwnedCleanupAction> const& actions
) {
    if (options.test_only_declared_owned_cleanup_source_type_allowlist.empty()) {
        for (auto const& action : actions) {
            add_owned_cleanup_declaration(declarations, owned_cleanup_declaration_for_action(action));
        }
        return;
    }

    for (auto declaration : declared_owned_cleanup_declarations_for_allowed_source_types(
             actions,
             options.test_only_declared_owned_cleanup_source_type_allowlist
         )) {
        add_owned_cleanup_declaration(declarations, std::move(declaration));
    }
}

}  // namespace

auto format_computed_dynamic_array_for_production_sequence_metadata(
    ComputedDynamicArrayForProductionSequenceMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "production sequence",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_production_sequence_metadata_report(
    std::vector<ComputedDynamicArrayForProductionSequenceMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& sequence) {
            return format_computed_dynamic_array_for_production_sequence_metadata(sequence);
        }
    );
}

auto format_computed_dynamic_array_for_descriptor_render_metadata(
    ComputedDynamicArrayForDescriptorRenderMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "descriptor render",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    append_if_present(output, "descriptor", metadata.descriptor_storage_name);
    append_if_present(output, "value", metadata.descriptor_value_name);
    append_if_present(output, "data", metadata.data_pointer_name);
    append_if_present(output, "length", metadata.length_name);
    append_if_present(output, "capacity", metadata.capacity_name);
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_descriptor_render_metadata_report(
    std::vector<ComputedDynamicArrayForDescriptorRenderMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& render) {
            return format_computed_dynamic_array_for_descriptor_render_metadata(render);
        }
    );
}

auto format_computed_dynamic_array_for_loop_control_render_metadata(
    ComputedDynamicArrayForLoopControlRenderMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "loop control render",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    append_if_present(output, "condition", metadata.condition_block_name);
    append_if_present(output, "body", metadata.body_block_name);
    append_if_present(output, "continue", metadata.continue_block_name);
    append_if_present(output, "exit", metadata.exit_block_name);
    append_if_present(output, "index", metadata.index_name);
    append_if_present(output, "next", metadata.next_index_name);
    append_if_present(output, "bounds", metadata.bounds_check_name);
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_loop_control_render_metadata_report(
    std::vector<ComputedDynamicArrayForLoopControlRenderMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& render) {
            return format_computed_dynamic_array_for_loop_control_render_metadata(render);
        }
    );
}

auto format_computed_dynamic_array_for_element_address_render_metadata(
    ComputedDynamicArrayForElementAddressRenderMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    output << "computed DynamicArray for element address render";
    append_if_present(output, "function", metadata.enclosing_function_name);
    if (metadata.source_line != 0) {
        output << " line " << metadata.source_line;
    }
    append_if_present(output, "source", metadata.source_type_name);
    append_if_present(output, "element", metadata.element_source_type_name);
    append_if_present(output, "lowers-to", metadata.element_llvm_type_name);
    append_if_present(output, "owner", metadata.cleanup_owner_name);
    append_if_present(output, "data", metadata.data_pointer_name);
    append_if_present(output, "index", metadata.index_name);
    append_if_present(output, "address", metadata.element_address_name);
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_element_address_render_metadata_report(
    std::vector<ComputedDynamicArrayForElementAddressRenderMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& render) {
            return format_computed_dynamic_array_for_element_address_render_metadata(render);
        }
    );
}

auto format_computed_dynamic_array_for_element_load_render_metadata(
    ComputedDynamicArrayForElementLoadRenderMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    output << "computed DynamicArray for element load render";
    append_if_present(output, "function", metadata.enclosing_function_name);
    if (metadata.source_line != 0) {
        output << " line " << metadata.source_line;
    }
    append_if_present(output, "source", metadata.source_type_name);
    append_if_present(output, "element", metadata.element_source_type_name);
    append_if_present(output, "lowers-to", metadata.element_llvm_type_name);
    append_if_present(output, "owner", metadata.cleanup_owner_name);
    append_if_present(output, "address", metadata.element_address_name);
    append_if_present(output, "item", metadata.item_value_name);
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_element_load_render_metadata_report(
    std::vector<ComputedDynamicArrayForElementLoadRenderMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& render) {
            return format_computed_dynamic_array_for_element_load_render_metadata(render);
        }
    );
}

auto format_computed_dynamic_array_for_loop_continue_render_metadata(
    ComputedDynamicArrayForLoopContinueRenderMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "loop continue render",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    append_if_present(output, "continue", metadata.continue_block_name);
    append_if_present(output, "condition", metadata.condition_block_name);
    append_if_present(output, "index", metadata.index_name);
    append_if_present(output, "next", metadata.next_index_name);
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_loop_continue_render_metadata_report(
    std::vector<ComputedDynamicArrayForLoopContinueRenderMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& render) {
            return format_computed_dynamic_array_for_loop_continue_render_metadata(render);
        }
    );
}

auto format_computed_dynamic_array_for_loop_render_sequence_metadata(
    ComputedDynamicArrayForLoopRenderSequenceMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "loop render sequence",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    append_if_present(output, "body", metadata.body_block_name);
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_loop_render_sequence_metadata_report(
    std::vector<ComputedDynamicArrayForLoopRenderSequenceMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& sequence) {
            return format_computed_dynamic_array_for_loop_render_sequence_metadata(sequence);
        }
    );
}

auto format_computed_dynamic_array_for_loop_exit_cleanup_metadata(
    ComputedDynamicArrayForLoopExitCleanupMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "loop exit cleanup",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    append_if_present(output, "exit", metadata.exit_block_name);
    append_if_present(output, "from", metadata.loop_entry_cleanup_owner_name);
    append_if_present(output, "to", metadata.loop_exit_cleanup_owner_name);
    append_if_present(output, "operation", metadata.cleanup_resumption_operation_name);
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_loop_exit_cleanup_metadata_report(
    std::vector<ComputedDynamicArrayForLoopExitCleanupMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& cleanup) {
            return format_computed_dynamic_array_for_loop_exit_cleanup_metadata(cleanup);
        }
    );
}

auto format_computed_dynamic_array_for_cleanup_transition_metadata(
    ComputedDynamicArrayForCleanupTransitionMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "cleanup transition",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    append_if_present(output, "acquire-from", metadata.acquisition_source_owner_name);
    append_if_present(output, "acquire-to", metadata.acquisition_target_owner_name);
    append_if_present(output, "acquire-operation", metadata.acquisition_operation_name);
    append_if_present(output, "resume-from", metadata.resumption_source_owner_name);
    append_if_present(output, "resume-to", metadata.resumption_target_owner_name);
    append_if_present(output, "resume-operation", metadata.resumption_operation_name);
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_cleanup_transition_metadata_report(
    std::vector<ComputedDynamicArrayForCleanupTransitionMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& transition) {
            return format_computed_dynamic_array_for_cleanup_transition_metadata(transition);
        }
    );
}

auto format_computed_dynamic_array_for_consumed_cleanup_descriptor_metadata(
    ComputedDynamicArrayForConsumedCleanupDescriptorMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "consumed cleanup descriptor model",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.finalization_plan.cleanup_owner_name
    );
    append_if_present(output, "descriptor", metadata.finalization_plan.descriptor_storage_name);
    append_if_present(output, "cleanup-operation", metadata.finalization_plan.cleanup_operation_name);
    output << " [generic finalization proof referenced]";
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_consumed_cleanup_descriptor_metadata_report(
    std::vector<ComputedDynamicArrayForConsumedCleanupDescriptorMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& descriptor) {
            return format_computed_dynamic_array_for_consumed_cleanup_descriptor_metadata(descriptor);
        }
    );
}

auto format_computed_dynamic_array_for_production_emission_gate_metadata(
    ComputedDynamicArrayForProductionEmissionGateMetadata const& metadata
) -> std::string {
    auto output = std::ostringstream {};
    append_computed_dynamic_array_for_metadata_prefix(
        output,
        "production emission gate",
        metadata.enclosing_function_name,
        metadata.source_line,
        metadata.source_type_name,
        metadata.element_source_type_name,
        metadata.cleanup_owner_name
    );
    output << (metadata.ownership_ready ? " [ownership ready]" : " [ownership missing]");
    output << (metadata.loop_render_ready ? " [loop render ready]" : " [loop render missing]");
    output << (metadata.loop_cleanup_ownership_ready ? " [loop cleanup ownership ready]" :
        " [loop cleanup ownership missing]");
    output << (metadata.function_cleanup_resumption_ready ? " [function cleanup resumption ready]" :
        " [function cleanup resumption missing]");
    output << (metadata.exit_cleanup_ready ? " [exit cleanup ready]" : " [exit cleanup missing]");
    output << (metadata.production_sequence_render_planned ? " [production sequence planned]" :
        " [production sequence missing]");
    output << (metadata.production_emission_mutation_allowed ? " [production emission mutation allowed]" :
        " [production emission mutation blocked]");
    output << (metadata.production_emission_enabled ? " [production emission enabled]" :
        " [production emission disabled]");
    output << " snippets " << metadata.rendered_ir.size();
    output << " (metadata only)";
    return output.str();
}

auto format_computed_dynamic_array_for_production_emission_gate_metadata_report(
    std::vector<ComputedDynamicArrayForProductionEmissionGateMetadata> const& metadata
) -> std::vector<std::string> {
    return format_computed_dynamic_array_for_metadata_report(
        metadata,
        [](auto const& gate) {
            return format_computed_dynamic_array_for_production_emission_gate_metadata(gate);
        }
    );
}

auto LlvmIrEmissionResult::has_errors() const -> bool {
    return diagnostics.has_errors();
}

auto LlvmIrEmissionResult::render(std::string_view path) const -> std::string {
    return diagnostics.render(path);
}

auto LlvmIrEmissionResult::planned_drop_report() const -> std::vector<std::string> {
    return format_owned_cleanup_declaration_report(owned_cleanup_declarations);
}

auto LlvmIrEmissionResult::dynamic_array_construction_plan_report() const -> std::vector<std::string> {
    return format_dynamic_array_construction_plan_report(dynamic_array_construction_plans);
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_production_sequence_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_production_sequence_metadata_report(
        computed_dynamic_array_for_production_sequences
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_descriptor_render_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_descriptor_render_metadata_report(
        computed_dynamic_array_for_descriptor_renders
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_loop_control_render_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_loop_control_render_metadata_report(
        computed_dynamic_array_for_loop_control_renders
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_element_address_render_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_element_address_render_metadata_report(
        computed_dynamic_array_for_element_address_renders
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_element_load_render_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_element_load_render_metadata_report(
        computed_dynamic_array_for_element_load_renders
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_loop_continue_render_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_loop_continue_render_metadata_report(
        computed_dynamic_array_for_loop_continue_renders
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_loop_render_sequence_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_loop_render_sequence_metadata_report(
        computed_dynamic_array_for_loop_render_sequences
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_loop_exit_cleanup_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_loop_exit_cleanup_metadata_report(
        computed_dynamic_array_for_loop_exit_cleanups
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_cleanup_transition_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_cleanup_transition_metadata_report(
        computed_dynamic_array_for_cleanup_transitions
    );
}

auto LlvmIrEmissionResult::consumed_descriptor_finalization_plan_report() const
    -> std::vector<std::string> {
    auto lines = std::vector<std::string> {};
    lines.reserve(
        computed_dynamic_array_for_consumed_cleanup_descriptors.size() +
        consumed_descriptor_finalization_plans.size()
    );
    for (auto const& descriptor : computed_dynamic_array_for_consumed_cleanup_descriptors) {
        lines.push_back(format_consumed_descriptor_finalization_plan(descriptor.finalization_plan));
    }
    for (auto const& plan : consumed_descriptor_finalization_plans) {
        lines.push_back(format_consumed_descriptor_finalization_plan(plan));
    }
    return lines;
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_consumed_cleanup_descriptor_model_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_consumed_cleanup_descriptor_metadata_report(
        computed_dynamic_array_for_consumed_cleanup_descriptors
    );
}

auto LlvmIrEmissionResult::computed_dynamic_array_for_production_emission_gate_report() const
    -> std::vector<std::string> {
    return format_computed_dynamic_array_for_production_emission_gate_metadata_report(
        computed_dynamic_array_for_production_emission_gates
    );
}

auto LlvmIrEmissionResult::dynamic_array_runtime_request_report() const -> std::vector<std::string> {
    return format_dynamic_array_runtime_request_report(dynamic_array_runtime_operations);
}

auto LlvmIrEmissionResult::emitted_drop_declaration_report() const -> std::vector<std::string> {
    return format_emitted_owned_cleanup_declaration_report(owned_cleanup_declarations);
}

auto LlvmIrEmissionResult::owned_cleanup_action_report() const -> std::vector<std::string> {
    return format_owned_cleanup_action_report(owned_cleanup_actions);
}

auto LlvmIrEmissionResult::owned_cleanup_authorization_report() const -> std::vector<std::string> {
    auto lines = std::vector<std::string> {};
    for (auto const& cleanup : drop_cleanups) {
        auto authorization = plan_owned_cleanup_authorization(
            cleanup,
            owned_cleanup_declarations,
            semantic_owned_cleanup_lowering_authorizations
        );
        if (
            authorization.authorized ||
            (authorization.semantic_lowering_blockers.empty() && authorization.missing_declarations.empty())
        ) {
            continue;
        }
        auto cleanup_lines = format_owned_cleanup_authorization_report(cleanup, authorization);
        lines.insert(lines.end(), cleanup_lines.begin(), cleanup_lines.end());
    }
    return lines;
}

auto LlvmIrEmissionResult::owned_cleanup_readiness_snapshot() const -> OwnedCleanupReadinessSnapshot {
    return plan_owned_cleanup_readiness_snapshot(
        semantic_owned_cleanup_lowering_authorizations,
        owned_cleanup_declarations,
        drop_cleanups
    );
}

auto LlvmIrEmissionResult::owned_cleanup_readiness_snapshot_report() const -> std::vector<std::string> {
    return format_owned_cleanup_readiness_snapshot_report(owned_cleanup_readiness_snapshot());
}

auto LlvmIrEmissionResult::owned_cleanup_readiness_summary() const -> OwnedCleanupReadinessSummary {
    return summarize_owned_cleanup_readiness(owned_cleanup_readiness_snapshot());
}

auto LlvmIrEmissionResult::owned_cleanup_readiness_summary_report() const -> std::vector<std::string> {
    return {format_owned_cleanup_readiness_summary(owned_cleanup_readiness_summary())};
}

auto LlvmIrEmissionResult::owned_cleanup_readiness_relation_report() const -> std::vector<std::string> {
    return format_owned_cleanup_readiness_relation_report(owned_cleanup_readiness_snapshot());
}

auto emit_module(
    syntax::ModuleSyntax const& module,
    semantics::SemanticAnalysisResult const& semantic_result,
    LlvmIrEmissionOptions const& options,
    bool metadata_only
) -> LlvmIrEmissionResult {
    auto result = LlvmIrEmissionResult {};
    result.semantic_owned_cleanup_lowering_authorizations = options.semantic_owned_cleanup_lowering_authorizations;
    if (semantic_result.has_errors()) {
        result.diagnostics.error(1, "cannot lower module with semantic errors");
        return result;
    }

    auto output = std::ostringstream {};
    output << "; Orison LLVM IR scaffold\n";
    if (!module.package_name.empty()) {
        output << "; package " << module.package_name << "\n";
    }
    output << "\n";

    auto context = build_lowering_context(
        module,
        semantic_result.semantic_module,
        result.diagnostics,
        options.generic_function_specialization_requests,
        options.imported_record_declarations,
        options.imported_choice_declarations,
        options.imported_type_declarations,
        options.imported_constant_declarations
    );
    result.generic_function_specialization_requests =
        context.generic_function_specialization_requests;
    if (result.has_errors()) {
        return result;
    }
    if (dynamic_array_parameter_descriptors_enabled(options)) {
        enable_dynamic_array_parameter_descriptors(module, context, options);
    }
    auto string_constants = collect_string_constants(module);
    auto emission_context = LoweringEmissionContext {
        .lowering = context,
        .string_constants = string_constants,
        .options = options,
    };
    result.drop_cleanups = plan_concurrency_drop_cleanups(
        module,
        emission_context,
        semantic_result
    );
    for (auto const& cleanup : result.drop_cleanups) {
        result.owned_cleanup_actions.insert(
            result.owned_cleanup_actions.end(),
            cleanup.actions.begin(),
            cleanup.actions.end()
        );
    }
    if (options.test_only_declared_owned_cleanup_source_type_allowlist.empty()) {
        for (auto const& action : result.owned_cleanup_actions) {
            add_owned_cleanup_declaration(
                result.owned_cleanup_declarations,
                owned_cleanup_declaration_for_action(action)
            );
        }
        for (auto declaration : declared_owned_cleanup_declarations_for_authorized_semantic_owned_cleanups(
                 result.semantic_owned_cleanup_lowering_authorizations
             )) {
            add_owned_cleanup_declaration(result.owned_cleanup_declarations, std::move(declaration));
        }
        if (options.enable_runtime_indexed_cleanup_semantic_owned_cleanup_emission) {
            for (auto declaration : declared_owned_cleanup_declarations_for_runtime_indexed_cleanup(module)) {
                add_owned_cleanup_declaration(result.owned_cleanup_declarations, std::move(declaration));
            }
        }
    } else {
        result.owned_cleanup_declarations = declared_owned_cleanup_declarations_for_allowed_source_types(
            result.owned_cleanup_actions,
            options.test_only_declared_owned_cleanup_source_type_allowlist
        );
    }
    result.generated_module_type_symbols = collect_emitted_record_type_symbols(module, context);
    auto module_symbol_registry = ModuleSymbolRegistry {};
    if (!validate_generated_type_symbols(
            result.generated_module_type_symbols,
            module_symbol_registry,
            result.diagnostics
        )) {
        return result;
    }
    output << emit_record_layouts(module, context);
    result.dynamic_array_runtime_operations = collect_dynamic_array_runtime_operations(
        options,
        module,
        context,
        result.diagnostics,
        result.dynamic_array_construction_plans
    );
    auto const authorized_cleanup_requires_dynamic_array_deallocation = std::ranges::any_of(
        result.semantic_owned_cleanup_lowering_authorizations,
        [&](semantics::OwnedCleanupLoweringAuthorization const& authorization) {
            return authorization.authorized &&
                owned_cleanup_type_requires_dynamic_array_deallocation(
                    authorization.site.source_type_name,
                    context
                );
        }
    );
    auto const concrete_alias_requires_dynamic_array_deallocation = std::ranges::any_of(
        context.type_aliases,
        [&](auto const& alias) {
            return owned_cleanup_type_requires_dynamic_array_deallocation(alias.first, context);
        }
    );
    auto const aggregate_layout_requires_dynamic_array_deallocation =
        std::ranges::any_of(
            context.records,
            [&](auto const& record) {
                return owned_cleanup_type_requires_dynamic_array_deallocation(record.first, context);
            }
        ) ||
        std::ranges::any_of(
            context.choices,
            [&](auto const& choice) {
                return owned_cleanup_type_requires_dynamic_array_deallocation(choice.first, context);
            }
        );
    if (authorized_cleanup_requires_dynamic_array_deallocation ||
        concrete_alias_requires_dynamic_array_deallocation ||
        aggregate_layout_requires_dynamic_array_deallocation) {
        push_dynamic_array_runtime_operation_once(
            result.dynamic_array_runtime_operations,
            DynamicArrayRuntimeOperation::deallocate
        );
    }
    if (result.has_errors()) {
        return result;
    }
    if (dynamic_array_descriptor_cleanup_planning_enabled(options)) {
        result.dynamic_array_descriptor_cleanup_plans = collect_dynamic_array_descriptor_cleanup_plans(
            module,
            semantic_result,
            context,
            options,
            result.diagnostics
        );
        if (result.has_errors()) {
            return result;
        }
        result.dynamic_array_descriptor_lifetime_plans =
            collect_dynamic_array_descriptor_lifetime_plans(
                semantic_result,
                result.dynamic_array_descriptor_cleanup_plans
            );
        result.dynamic_array_cleanup_obligations = plan_dynamic_array_descriptor_cleanup_obligations(
            result.dynamic_array_descriptor_cleanup_plans,
            result.dynamic_array_construction_plans.size(),
            module.package_name
        );
        result.dynamic_array_cleanup_sequence_plans = plan_dynamic_array_cleanup_sequences(
            result.dynamic_array_cleanup_obligations
        );
        result.dynamic_array_cleanup_sequence_verifications = verify_dynamic_array_cleanup_sequence_plans(
            result.dynamic_array_cleanup_sequence_plans
        );
        if (dynamic_array_cleanup_emission_enabled(options)) {
            result.dynamic_array_cleanup_emission_capability = prove_dynamic_array_cleanup_emission_capability(
                dynamic_array_parameter_descriptors_enabled(options) &&
                    dynamic_array_cleanup_emission_enabled(options),
                result.dynamic_array_descriptor_cleanup_plans,
                result.dynamic_array_cleanup_sequence_verifications,
                result.dynamic_array_cleanup_obligations,
                result.semantic_owned_cleanup_lowering_authorizations
            );
            for (auto const& plan : result.dynamic_array_descriptor_cleanup_plans) {
                if (plan.descriptor_storage_status ==
                        DynamicArrayDescriptorStorageStatus::audit_parameter_descriptor ||
                    plan.descriptor_storage_status ==
                    DynamicArrayDescriptorStorageStatus::bound_parameter_descriptor) {
                    push_dynamic_array_runtime_operation_once(
                        result.dynamic_array_runtime_operations,
                        DynamicArrayRuntimeOperation::deallocate
                    );
                    break;
                }
            }
        }
    }
    if (options.collect_computed_dynamic_array_for_descriptor_renders) {
        result.computed_dynamic_array_for_descriptor_renders =
            collect_computed_dynamic_array_for_descriptor_renders(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_descriptor_render_ir,
            result.computed_dynamic_array_for_descriptor_renders
        );
    }
    if (options.collect_computed_dynamic_array_for_loop_control_renders) {
        result.computed_dynamic_array_for_loop_control_renders =
            collect_computed_dynamic_array_for_loop_control_renders(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_loop_control_render_ir,
            result.computed_dynamic_array_for_loop_control_renders
        );
    }
    if (options.collect_computed_dynamic_array_for_element_address_renders) {
        result.computed_dynamic_array_for_element_address_renders =
            collect_computed_dynamic_array_for_element_address_renders(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_element_address_render_ir,
            result.computed_dynamic_array_for_element_address_renders
        );
    }
    if (options.collect_computed_dynamic_array_for_element_load_renders) {
        result.computed_dynamic_array_for_element_load_renders =
            collect_computed_dynamic_array_for_element_load_renders(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_element_load_render_ir,
            result.computed_dynamic_array_for_element_load_renders
        );
    }
    if (options.collect_computed_dynamic_array_for_loop_continue_renders) {
        result.computed_dynamic_array_for_loop_continue_renders =
            collect_computed_dynamic_array_for_loop_continue_renders(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_loop_continue_render_ir,
            result.computed_dynamic_array_for_loop_continue_renders
        );
    }
    if (options.collect_computed_dynamic_array_for_loop_render_sequences) {
        result.computed_dynamic_array_for_loop_render_sequences =
            collect_computed_dynamic_array_for_loop_render_sequences(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_loop_render_sequence_ir,
            result.computed_dynamic_array_for_loop_render_sequences
        );
    }
    if (options.collect_computed_dynamic_array_for_loop_exit_cleanups) {
        result.computed_dynamic_array_for_loop_exit_cleanups =
            collect_computed_dynamic_array_for_loop_exit_cleanups(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_loop_exit_cleanup_ir,
            result.computed_dynamic_array_for_loop_exit_cleanups
        );
    }
    if (options.collect_computed_dynamic_array_for_cleanup_transitions) {
        result.computed_dynamic_array_for_cleanup_transitions =
            collect_computed_dynamic_array_for_cleanup_transitions(module, context);
    }
    result.computed_dynamic_array_for_consumed_cleanup_descriptors =
        collect_computed_dynamic_array_for_consumed_cleanup_descriptors(module, context, options);
    if (options.collect_computed_dynamic_array_for_production_emission_gates) {
        result.computed_dynamic_array_for_production_emission_gates =
            collect_computed_dynamic_array_for_production_emission_gates(module, context, options);
        append_rendered_ir(
            result.computed_dynamic_array_for_production_emission_gate_ir,
            result.computed_dynamic_array_for_production_emission_gates
        );
    }
    if (options.collect_computed_dynamic_array_for_production_sequences ||
        options.emit_computed_dynamic_array_for_production_sequence_comments) {
        result.computed_dynamic_array_for_production_sequences =
            collect_computed_dynamic_array_for_production_sequences(module, context);
        append_rendered_ir(
            result.computed_dynamic_array_for_production_sequence_ir,
            result.computed_dynamic_array_for_production_sequences
        );
        if (options.emit_computed_dynamic_array_for_production_sequence_comments) {
            result.computed_dynamic_array_for_production_sequence_module_ir =
                render_computed_dynamic_array_for_production_sequence_module_comments(
                    result.computed_dynamic_array_for_production_sequences
                );
        }
    }
    if (options.test_only_render_dynamic_array_element_owned_cleanup_walks ||
        dynamic_array_cleanup_emission_enabled(options)) {
        auto dynamic_array_owned_cleanups =
            collect_dynamic_array_element_owned_cleanups(
                result.dynamic_array_construction_plans,
                options.fixture_dynamic_array_construction_requests,
                module.package_name
            );
        auto dynamic_array_descriptor_owned_cleanups = std::vector<ConcurrencyDropCleanupPlan> {};
        dynamic_array_descriptor_owned_cleanups.reserve(result.dynamic_array_cleanup_obligations.size());
        for (auto const& obligation : result.dynamic_array_cleanup_obligations) {
            dynamic_array_descriptor_owned_cleanups.push_back(
                owned_cleanup_for_dynamic_array_cleanup_obligation(obligation)
            );
        }
        dynamic_array_owned_cleanups.insert(
            dynamic_array_owned_cleanups.end(),
            std::make_move_iterator(dynamic_array_descriptor_owned_cleanups.begin()),
            std::make_move_iterator(dynamic_array_descriptor_owned_cleanups.end())
        );
        for (auto& cleanup : dynamic_array_owned_cleanups) {
            for (auto& action : cleanup.actions) {
                auto const authorization = std::ranges::find_if(
                    result.semantic_owned_cleanup_lowering_authorizations,
                    [&](auto const& candidate) {
                        return candidate.authorized &&
                            candidate.site.source_type_name == action.source_type_name &&
                            !candidate.site.abi_symbol_name.empty();
                    }
                );
                if (authorization != result.semantic_owned_cleanup_lowering_authorizations.end()) {
                    action.symbol_name = authorization->site.abi_symbol_name;
                }
            }
            result.owned_cleanup_actions.insert(
                result.owned_cleanup_actions.end(),
                cleanup.actions.begin(),
                cleanup.actions.end()
            );
            add_dynamic_array_owned_cleanup_declarations(
                options,
                result.owned_cleanup_declarations,
                cleanup.actions
            );
            result.generated_module_symbols.push_back(GeneratedModuleSymbol {
                .symbol_name = cleanup.cleanup_symbol_name,
                .category = "generated dynamic array cleanup helper",
                .line = cleanup.actions.empty() ? 1 : cleanup.actions.front().discovery_line,
            });
            result.drop_cleanups.push_back(std::move(cleanup));
        }
    }
    if (dynamic_array_allocation_calls_enabled(options)) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto call_ir = emit_dynamic_array_allocation_call(
                result.dynamic_array_construction_plans[index],
                "%dynamic_array_alloc" + std::to_string(index)
            );
            if (options.enable_dynamic_array_construction_lowering) {
                result.dynamic_array_allocation_call_ir.push_back(call_ir);
            }
            if (options.test_only_render_dynamic_array_allocation_calls) {
                result.fixture_dynamic_array_allocation_call_ir.push_back(std::move(call_ir));
            }
        }
    }
    if (options.test_only_render_dynamic_array_grow_calls) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_grow_call_ir.push_back(
                emit_dynamic_array_grow_call(
                    result.dynamic_array_construction_plans[index],
                    prefix + ".grown",
                    "%dynamic_array_alloc" + std::to_string(index),
                    prefix + ".grow.next.capacity"
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_deallocation_calls) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_deallocation_call_ir.push_back(
                emit_dynamic_array_deallocation_call(
                    result.dynamic_array_construction_plans[index],
                    prefix + ".data",
                    prefix + ".capacity"
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_descriptor_bindings) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            result.fixture_dynamic_array_descriptor_binding_ir.push_back(
                emit_dynamic_array_descriptor_binding(
                    result.dynamic_array_construction_plans[index],
                    "%dynamic_array" + std::to_string(index) + ".addr",
                    "%dynamic_array_alloc" + std::to_string(index)
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_descriptor_projections) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto descriptor_name = "%dynamic_array_alloc" + std::to_string(index);
            result.fixture_dynamic_array_descriptor_projection_ir.push_back(
                emit_dynamic_array_descriptor_field_projection(
                    "%dynamic_array" + std::to_string(index) + ".data",
                    descriptor_name,
                    DynamicArrayDescriptorField::data
                )
            );
            result.fixture_dynamic_array_descriptor_projection_ir.push_back(
                emit_dynamic_array_descriptor_field_projection(
                    "%dynamic_array" + std::to_string(index) + ".length",
                    descriptor_name,
                    DynamicArrayDescriptorField::length
                )
            );
            result.fixture_dynamic_array_descriptor_projection_ir.push_back(
                emit_dynamic_array_descriptor_field_projection(
                    "%dynamic_array" + std::to_string(index) + ".capacity",
                    descriptor_name,
                    DynamicArrayDescriptorField::capacity
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_bounds_checks) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_bounds_check_ir.push_back(
                emit_dynamic_array_bounds_check(
                    prefix + ".index.in_bounds",
                    prefix + ".index",
                    prefix + ".length",
                    DynamicArrayBoundsCheckKind::index_within_length
                )
            );
            result.fixture_dynamic_array_bounds_check_ir.push_back(
                emit_dynamic_array_bounds_check(
                    prefix + ".append.has_capacity",
                    prefix + ".length",
                    prefix + ".capacity",
                    DynamicArrayBoundsCheckKind::append_has_capacity
                )
            );
            result.fixture_dynamic_array_bounds_check_ir.push_back(
                emit_dynamic_array_bounds_check(
                    prefix + ".length.within_capacity",
                    prefix + ".length",
                    prefix + ".capacity",
                    DynamicArrayBoundsCheckKind::length_within_capacity
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_element_addresses) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_element_address_ir.push_back(
                emit_dynamic_array_element_address(
                    result.dynamic_array_construction_plans[index],
                    prefix + ".element.addr",
                    prefix + ".data",
                    prefix + ".index"
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_element_loads) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_element_load_ir.push_back(
                emit_dynamic_array_element_load(
                    result.dynamic_array_construction_plans[index],
                    prefix + ".element",
                    prefix + ".element.addr"
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_element_stores) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_element_store_ir.push_back(
                emit_dynamic_array_element_store(
                    result.dynamic_array_construction_plans[index],
                    prefix + ".value",
                    prefix + ".element.addr"
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_descriptor_length_updates) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_descriptor_length_update_ir.push_back(
                emit_dynamic_array_descriptor_length_update(
                    prefix + ".updated",
                    prefix + ".next.length",
                    "%dynamic_array_alloc" + std::to_string(index),
                    prefix + ".length"
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_descriptor_write_backs) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_descriptor_write_back_ir.push_back(
                emit_dynamic_array_descriptor_write_back(
                    prefix + ".updated",
                    prefix + ".addr"
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_append_sequences) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_append_sequence_ir.push_back(
                emit_dynamic_array_append_sequence(
                    result.dynamic_array_construction_plans[index],
                    "%dynamic_array_alloc" + std::to_string(index),
                    prefix + ".addr",
                    prefix + ".data",
                    prefix + ".length",
                    prefix + ".capacity",
                    prefix + ".value",
                    prefix
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_grow_sequences) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_grow_sequence_ir.push_back(
                emit_dynamic_array_grow_sequence(
                    result.dynamic_array_construction_plans[index],
                    "%dynamic_array_alloc" + std::to_string(index),
                    prefix + ".addr",
                    prefix + ".capacity",
                    prefix
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_append_with_grow_sequences) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_append_with_grow_sequence_ir.push_back(
                emit_dynamic_array_append_with_grow_sequence(
                    result.dynamic_array_construction_plans[index],
                    "%dynamic_array_alloc" + std::to_string(index),
                    prefix + ".addr",
                    prefix + ".data",
                    prefix + ".length",
                    prefix + ".capacity",
                    prefix + ".value",
                    prefix
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_cleanup_sequences) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_cleanup_sequence_ir.push_back(
                emit_dynamic_array_cleanup_sequence(
                    result.dynamic_array_construction_plans[index],
                    "%dynamic_array_alloc" + std::to_string(index),
                    prefix
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_descriptor_load_cleanup_sequences) {
        auto offset = result.dynamic_array_construction_plans.size();
        for (auto index = std::size_t {0}; index < result.dynamic_array_descriptor_cleanup_plans.size(); ++index) {
            auto ordinal = offset + index;
            auto prefix = "%dynamic_array" + std::to_string(ordinal);
            result.fixture_dynamic_array_descriptor_load_cleanup_sequence_ir.push_back(
                emit_dynamic_array_descriptor_load_cleanup_sequence(
                    result.dynamic_array_descriptor_cleanup_plans[index],
                    prefix + ".descriptor",
                    prefix
                )
            );
        }
    }
    if (options.test_only_render_dynamic_array_element_owned_cleanup_walks) {
        for (auto index = std::size_t {0}; index < result.dynamic_array_construction_plans.size(); ++index) {
            auto prefix = "%dynamic_array" + std::to_string(index);
            result.fixture_dynamic_array_element_owned_cleanup_walk_ir.push_back(
                emit_dynamic_array_element_owned_cleanup_walk(
                    result.dynamic_array_construction_plans[index],
                    prefix + ".cleanup.data",
                    prefix + ".cleanup.length",
                    prefix
                )
            );
        }
        auto offset = result.dynamic_array_construction_plans.size();
        for (auto index = std::size_t {0}; index < result.dynamic_array_descriptor_cleanup_plans.size(); ++index) {
            auto ordinal = offset + index;
            auto prefix = "%dynamic_array" + std::to_string(ordinal);
            result.fixture_dynamic_array_element_owned_cleanup_walk_ir.push_back(
                emit_dynamic_array_element_owned_cleanup_walk(
                    result.dynamic_array_descriptor_cleanup_plans[index],
                    prefix + ".cleanup.data",
                    prefix + ".cleanup.length",
                    prefix
                )
            );
        }
    }
    if (metadata_only) {
        for (auto const& line : result.computed_dynamic_array_for_production_sequence_module_ir) {
            output << line;
        }
        result.ir_text = output.str();
        return result;
    }
    std::erase_if(
        result.owned_cleanup_declarations,
        [&](OwnedCleanupDeclaration const& declaration) {
            return context.choices.contains(declaration.source_type_name) &&
                !owned_cleanup_type_requires_dynamic_array_deallocation(
                    declaration.source_type_name,
                    context
                );
        }
    );
    auto concurrency_result_cleanup_types = collect_concurrency_result_cleanup_types(
        semantic_result,
        context
    );
    auto owned_cleanup_symbols = collect_owned_cleanup_definition_symbols(
        module,
        context,
        result.semantic_owned_cleanup_lowering_authorizations,
        concurrency_result_cleanup_types,
        options
    );
    auto const owned_cleanup_requires_dynamic_array_deallocation = std::ranges::any_of(
        context.records,
        [&](auto const& record) {
            auto const symbol = semantics::owned_cleanup_abi_symbol_name(
                module.package_name,
                record.first
            );
            return std::ranges::find(owned_cleanup_symbols, symbol) != owned_cleanup_symbols.end() &&
                owned_cleanup_type_requires_dynamic_array_deallocation(record.first, context);
        }
    );
    if (owned_cleanup_requires_dynamic_array_deallocation) {
        push_dynamic_array_runtime_operation_once(
            result.dynamic_array_runtime_operations,
            DynamicArrayRuntimeOperation::deallocate
        );
    }
    auto direct_owned_cleanup_symbols = collect_direct_owned_cleanup_definition_symbols(module);
    auto function_options = options;
    function_options.owned_cleanup_definition_symbols = owned_cleanup_symbols;
    function_options.owned_cleanup_definition_symbols.insert(
        function_options.owned_cleanup_definition_symbols.end(),
        direct_owned_cleanup_symbols.begin(),
        direct_owned_cleanup_symbols.end()
    );
    function_options.dynamic_array_descriptor_lifetime_plans =
        result.dynamic_array_descriptor_lifetime_plans;
    auto refresh_runtime_indexed_member_cleanup_binding_metadata = [&]() {
        result.runtime_indexed_member_cleanup_sibling_fields =
            collect_runtime_indexed_member_cleanup_sibling_fields(
                context,
                result.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans,
                owned_cleanup_symbols,
                result.semantic_owned_cleanup_lowering_authorizations
            );
        result.runtime_indexed_member_cleanup_helper_owned_cleanup_bindings =
            collect_runtime_indexed_member_cleanup_helper_owned_cleanup_bindings(
                result.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans,
                result.runtime_indexed_member_cleanup_sibling_fields
            );
        result.runtime_indexed_member_cleanup_helper_bodies =
            collect_runtime_indexed_member_cleanup_helper_bodies(
                result.runtime_indexed_member_cleanup_function_rewrite_edit_script_plans,
                result.runtime_indexed_member_cleanup_sibling_fields
            );
        refresh_runtime_indexed_member_cleanup_production_readiness_with_helper_bindings(
            result.runtime_indexed_member_cleanup_production_readiness,
            result.runtime_indexed_cleanup_audit_lines,
            result.runtime_indexed_member_cleanup_helper_owned_cleanup_bindings
        );
        refresh_runtime_indexed_member_cleanup_mutation_readiness_with_helper_bindings(
            result.runtime_indexed_member_cleanup_function_rewrite_edit_script_validations,
            result.runtime_indexed_member_cleanup_function_rewrite_staged_apply_plans,
            result.runtime_indexed_member_cleanup_module_mutation_gates,
            result.runtime_indexed_member_cleanup_promotion_checklists,
            result.runtime_indexed_member_cleanup_promotion_seams,
            result.runtime_indexed_member_cleanup_production_readiness,
            result.runtime_indexed_member_cleanup_typed_promotion_gates,
            result.runtime_indexed_member_cleanup_mutation_operation_plans,
            result.runtime_indexed_member_cleanup_mutation_operation_validations,
            result.runtime_indexed_member_cleanup_mutation_conflict_detections,
            result.runtime_indexed_member_cleanup_mutation_apply_authorizations,
            result.runtime_indexed_member_cleanup_mutation_apply_previews,
            result.runtime_indexed_member_cleanup_mutation_post_apply_verifications,
            result.runtime_indexed_member_cleanup_mutation_promotion_summaries,
            result.runtime_indexed_member_cleanup_mutation_production_readiness,
            result.runtime_indexed_member_cleanup_mutation_readiness_verdicts,
            result.runtime_indexed_member_cleanup_mutation_rewrite_authorizations,
            result.runtime_indexed_member_cleanup_mutation_rewrite_execution_plans,
            result.runtime_indexed_member_cleanup_mutation_rewrite_execution_verdicts,
            result.runtime_indexed_member_cleanup_mutation_rewrite_promotion_statuses,
            result.runtime_indexed_cleanup_audit_lines,
            result.runtime_indexed_member_cleanup_helper_owned_cleanup_bindings
        );
    };
    auto concurrency_runtime_operations = collect_concurrency_runtime_operations(
        module,
        semantic_result,
        owned_cleanup_symbols
    );
    for (auto const& function : module.functions) {
        if (auto plan = plan_async_main(function, semantic_result, context)) {
            if (has_runtime_fixed_array_index_read(function, module.choices, context, &*plan)) {
                push_dynamic_array_runtime_operation_once(
                    result.dynamic_array_runtime_operations, DynamicArrayRuntimeOperation::bounds_failed);
            }
            concurrency_runtime_operations.push_back(ConcurrencyRuntimeOperation::register_continuation);
            concurrency_runtime_operations.push_back(ConcurrencyRuntimeOperation::complete_main);
            concurrency_runtime_operations.push_back(ConcurrencyRuntimeOperation::wait_main);
            break;
        }
    }
    if (!validate_prelude_module_symbols(
            module,
            context,
            concurrency_runtime_operations,
            result.owned_cleanup_declarations,
            result.dynamic_array_runtime_operations,
            owned_cleanup_symbols,
            module_symbol_registry,
            result.diagnostics
        )) {
        return result;
    }
    output << emit_module_prelude(
        string_constants,
        context.foreign_declarations,
        concurrency_runtime_operations,
        result.owned_cleanup_declarations,
        result.dynamic_array_runtime_operations,
        owned_cleanup_symbols,
        context.imported_declarations
    );
    output << emit_interface_dispatch_definitions(context);
    output << emit_owned_cleanup_definitions(
        module,
        context,
        result.semantic_owned_cleanup_lowering_authorizations,
        result.owned_cleanup_declarations,
        concurrency_result_cleanup_types,
        options
    );
    for (auto const& function : module.functions) {
        if (is_uninstantiated_generic_function(function)) {
            continue;
        }
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            result.diagnostics.error(function.line, "lowering context is missing function signature");
            return result;
        }
        auto function_emission = emit_function_with_metadata(
            function,
            signature->second,
            context,
            string_constants,
            semantic_result,
            result.diagnostics,
            function_options
        );
        output << function_emission.ir_text;
        append_function_emission_reports(result, function_emission, module.package_name);
        output << "\n";
    }
    for (auto const& foreign_export : module.foreign_exports) {
        auto const& function = foreign_export.function;
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            result.diagnostics.error(function.line, "lowering context is missing foreign export signature");
            return result;
        }
        auto function_emission = emit_function_with_metadata(
            function,
            signature->second,
            context,
            string_constants,
            semantic_result,
            result.diagnostics,
            function_options
        );
        output << function_emission.ir_text;
        append_function_emission_reports(result, function_emission, module.package_name);
        output << "\n";
    }
    for (auto const& function_ptr : context.generic_function_specializations) {
        auto const& function = *function_ptr;
        if (context.imported_generic_function_specialization_names.contains(function.name)) {
            continue;
        }
        auto signature = context.functions.find(function.name);
        if (signature == context.functions.end()) {
            result.diagnostics.error(function.line, "lowering context is missing generic function specialization");
            return result;
        }
        auto function_emission = emit_function_with_metadata(
            function,
            signature->second,
            context,
            string_constants,
            semantic_result,
            result.diagnostics,
            function_options
        );
        output << function_emission.ir_text;
        append_function_emission_reports(result, function_emission, module.package_name);
        output << "\n";
    }
    refresh_runtime_indexed_member_cleanup_binding_metadata();

    auto method_index = std::size_t {0};
    auto emit_method = [&](syntax::TypeSyntax const& receiver_type, syntax::FunctionSyntax const& method) -> bool {
        if (method_index >= context.methods.size()) {
            result.diagnostics.error(method.line, "lowering context is missing method signature");
            return false;
        }
        auto const& lowered_method = context.methods[method_index++];
        if (is_uninstantiated_generic_function(method) || is_generic_receiver_pattern(receiver_type, module)) {
            return true;
        }
        auto function_emission = emit_function_with_metadata(
            method,
            lowered_method.signature,
            context,
            string_constants,
            semantic_result,
            result.diagnostics,
            function_options
        );
        output << function_emission.ir_text;
        append_function_emission_reports(result, function_emission, module.package_name);
        output << "\n";
        if (result.has_errors()) {
            refresh_runtime_indexed_member_cleanup_binding_metadata();
            return false;
        }
        return !result.has_errors();
    };

    for (auto const& implementation : module.implementations) {
        for (auto const& method : implementation.methods) {
            if (!emit_method(implementation.receiver_type, method)) {
                return result;
            }
        }
    }
    for (auto const& extension : module.extensions) {
        for (auto const& method : extension.methods) {
            if (!emit_method(extension.receiver_type, method)) {
                return result;
            }
        }
    }
    for (auto const& specialization : context.generic_method_specializations) {
        if (specialization.method == nullptr) {
            continue;
        }
        auto method = std::ranges::find_if(
            context.methods,
            [&](LoweredMethodSignature const& candidate) {
                return candidate.signature.symbol_name == specialization.symbol_name;
            }
        );
        if (method == context.methods.end()) {
            result.diagnostics.error(
                specialization.method->line,
                "lowering context is missing generic method specialization"
            );
            return result;
        }
        auto function_emission = emit_function_with_metadata(
            *specialization.method,
            method->signature,
            context,
            string_constants,
            semantic_result,
            result.diagnostics,
            function_options
        );
        output << function_emission.ir_text;
        append_function_emission_reports(result, function_emission, module.package_name);
        output << "\n";
        if (result.has_errors()) {
            refresh_runtime_indexed_member_cleanup_binding_metadata();
            return result;
        }
    }

    refresh_runtime_indexed_member_cleanup_binding_metadata();

    for (auto const& line : result.computed_dynamic_array_for_production_sequence_module_ir) {
        output << line;
    }

    if (!validate_generated_definition_symbols(
            result.generated_module_symbols,
            module_symbol_registry,
            result.diagnostics
        )) {
        return result;
    }

    if (!result.has_errors()) {
        auto ir_text = output.str();
        auto verifier = LlvmIrVerifier {};
        result.diagnostics = verifier.verify(ir_text);
        if (!result.has_errors()) {
            result.ir_text = std::move(ir_text);
        }
    }
    return result;
}

auto LlvmIrEmitter::emit(
    syntax::ModuleSyntax const& module,
    semantics::SemanticAnalysisResult const& semantic_result,
    LlvmIrEmissionOptions const& options
) const -> LlvmIrEmissionResult {
    return emit_module(module, semantic_result, options, false);
}

auto LlvmIrEmitter::emit_metadata(
    syntax::ModuleSyntax const& module,
    semantics::SemanticAnalysisResult const& semantic_result,
    LlvmIrEmissionOptions const& options
) const -> LlvmIrEmissionResult {
    return emit_module(module, semantic_result, options, true);
}

}  // namespace orison::lowering
