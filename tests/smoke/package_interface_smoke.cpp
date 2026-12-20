#include "orison/semantics/module_semantic_analyzer.hpp"
#include "orison/semantics/package_interface.hpp"

#include <algorithm>
#include <cassert>
#include <memory>
#include <string>

int main() {
    auto producer = orison::syntax::ModuleSyntax {};
    producer.package_name = "external.types";
    producer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Detail",
        .alias = "ExternalDetail",
        .from_package = "external.shared",
    });
    producer.type_aliases.push_back(orison::syntax::TypeAliasSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Identifier",
        .aliased_type = {.name = "UInt64"},
    });
    producer.type_aliases.push_back(orison::syntax::TypeAliasSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "SharedDetail",
        .aliased_type = {.name = "ExternalDetail"},
    });
    producer.type_aliases.push_back(orison::syntax::TypeAliasSyntax {
        .name = "InternalIdentifier",
        .aliased_type = {.name = "UInt64"},
    });
    producer.records.push_back(orison::syntax::RecordSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Pair",
        .generic_parameters = {"Left", "Right"},
        .fields = {
            orison::syntax::FieldSyntax {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "first",
                .type = {.name = "Left"},
            },
            orison::syntax::FieldSyntax {
                .name = "hidden",
                .type = {.name = "Right"},
            },
            orison::syntax::FieldSyntax {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "detail",
                .type = {.name = "ExternalDetail"},
            },
        },
    });
    producer.records.push_back(orison::syntax::RecordSyntax {.name = "InternalRecord"});
    producer.choices.push_back(orison::syntax::ChoiceSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Result",
        .generic_parameters = {"Value"},
        .variants = {
            orison::syntax::ChoiceVariantSyntax {
                .name = "Ok",
                .payloads = {{.name = "value", .type = {.name = "Value"}}},
            },
            orison::syntax::ChoiceVariantSyntax {
                .name = "Error",
                .payloads = {{.name = "reason", .type = {.name = "ExternalDetail"}}},
            },
        },
    });
    producer.interfaces.push_back(orison::syntax::InterfaceSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Reader",
    });
    producer.functions.push_back(orison::syntax::FunctionSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .is_async = true,
        .is_unsafe = true,
        .name = "transform",
        .generic_parameters = {"Value"},
        .parameters = {
            orison::syntax::ParameterSyntax {
                .name = "values",
                .type = {
                    .name = "shared.View",
                    .generic_arguments = {{.name = "Value"}},
                },
            },
        },
        .return_type = {
            .name = "Result",
            .generic_arguments = {{.name = "Value"}},
        },
        .where_constraints = {
            orison::syntax::WhereConstraintSyntax {
                .parameter_name = "Value",
                .requirements = {{.name = "Reader"}, {.name = "Shareable"}},
            },
        },
    });
    producer.functions.push_back(orison::syntax::FunctionSyntax {
        .name = "internal_transform",
        .return_type = {.name = "Unit"},
    });
    producer.constants.push_back(orison::syntax::ConstantSyntax {
        .name = "BASE",
        .type = {.name = "UInt32"},
        .initializer = {
            .kind = orison::syntax::ExpressionKind::integer_literal,
            .text = "40",
        },
    });
    auto answer_initializer = orison::syntax::ExpressionSyntax {
        .kind = orison::syntax::ExpressionKind::binary,
        .text = "+",
        .left = std::make_unique<orison::syntax::ExpressionSyntax>(orison::syntax::ExpressionSyntax {
            .kind = orison::syntax::ExpressionKind::name,
            .text = "BASE",
        }),
        .right = std::make_unique<orison::syntax::ExpressionSyntax>(orison::syntax::ExpressionSyntax {
            .kind = orison::syntax::ExpressionKind::integer_literal,
            .text = "2",
        }),
    };
    producer.constants.push_back(orison::syntax::ConstantSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "ANSWER",
        .type = {.name = "UInt32"},
        .initializer = std::move(answer_initializer),
    });
    producer.constants.push_back(orison::syntax::ConstantSyntax {
        .name = "REGISTER_ADDRESS",
        .type = {.name = "Address"},
        .initializer = {
            .kind = orison::syntax::ExpressionKind::integer_literal,
            .text = "0x4000_1000",
        },
    });
    auto pointer_initializer = orison::syntax::ExpressionSyntax {
        .kind = orison::syntax::ExpressionKind::call,
        .left = std::make_unique<orison::syntax::ExpressionSyntax>(orison::syntax::ExpressionSyntax {
            .kind = orison::syntax::ExpressionKind::name,
            .text = "Pointer",
            .generic_arguments = {{.name = "UInt32"}},
        }),
    };
    pointer_initializer.arguments.push_back(orison::syntax::ExpressionSyntax {
        .kind = orison::syntax::ExpressionKind::name,
        .text = "REGISTER_ADDRESS",
    });
    producer.constants.push_back(orison::syntax::ConstantSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "STATUS_POINTER",
        .type = {
            .name = "Pointer",
            .generic_arguments = {{.name = "UInt32"}},
        },
        .initializer = std::move(pointer_initializer),
    });

    auto package_interface = orison::semantics::build_package_interface(producer);
    assert(package_interface.package_name == "external.types");
    assert(package_interface.exported_type_declarations.size() == 5);

    auto find_export = [&](std::string const& name) {
        return std::ranges::find_if(
            package_interface.exported_type_declarations,
            [&](orison::semantics::PackageTypeDeclaration const& declaration) {
                return declaration.name == name;
            }
        );
    };
    auto identifier = find_export("Identifier");
    assert(identifier != package_interface.exported_type_declarations.end());
    assert(identifier->kind == orison::semantics::PackageTypeDeclarationKind::type_alias);
    assert(identifier->generic_arity == 0);
    assert(identifier->aliased_type_identity.has_value());
    assert(identifier->aliased_type_identity->declaration_name == "UInt64");
    auto shared_detail = find_export("SharedDetail");
    assert(shared_detail != package_interface.exported_type_declarations.end());
    assert(shared_detail->aliased_type_identity.has_value());
    assert(shared_detail->aliased_type_identity->package_name == "external.shared");
    assert(shared_detail->aliased_type_identity->declaration_name == "Detail");
    auto pair = find_export("Pair");
    assert(pair != package_interface.exported_type_declarations.end());
    assert(pair->kind == orison::semantics::PackageTypeDeclarationKind::record);
    assert(pair->generic_arity == 2);
    assert(pair->generic_parameters == std::vector<std::string>({"Left", "Right"}));
    assert(pair->public_record_fields.size() == 2);
    assert(pair->public_record_fields.front().name == "first");
    assert(pair->public_record_field_type_identities[1].package_name == "external.shared");
    assert(pair->public_record_field_type_identities[1].declaration_name == "Detail");
    auto result = find_export("Result");
    assert(result != package_interface.exported_type_declarations.end());
    assert(result->kind == orison::semantics::PackageTypeDeclarationKind::choice);
    assert(result->generic_arity == 1);
    assert(result->choice_variants.size() == 2);
    auto reader = find_export("Reader");
    assert(reader != package_interface.exported_type_declarations.end());
    assert(reader->kind == orison::semantics::PackageTypeDeclarationKind::interface_declaration);
    assert(reader->generic_arity == 0);
    assert(find_export("InternalIdentifier") == package_interface.exported_type_declarations.end());
    assert(find_export("InternalRecord") == package_interface.exported_type_declarations.end());
    assert(package_interface.exported_functions.size() == 1);
    assert(package_interface.exported_functions.front().name == "transform");
    assert(package_interface.exported_constants.size() == 2);
    assert(package_interface.exported_constants.front().name == "ANSWER");
    assert(package_interface.exported_constants.front().initializer_text == "(40 + 2)");
    assert(package_interface.exported_constants[1].name == "STATUS_POINTER");
    assert(
        package_interface.exported_constants[1].initializer_text ==
        "Pointer<UInt32>(0x4000_1000)"
    );

    auto serialized = orison::semantics::serialize_package_interface(package_interface);
    assert(
        serialized ==
        "orison-package-interface 1\n"
        "package external.types\n"
        "type alias Identifier 0\n"
        "alias Identifier UInt64 UInt64\n"
        "type record Pair 2 Left Right\n"
        "field Pair first Left Left\n"
        "field Pair detail ExternalDetail external.shared::Detail\n"
        "type interface Reader 0\n"
        "type choice Result 1 Value\n"
        "variant Result Ok 1 value Value Value\n"
        "variant Result Error 1 reason ExternalDetail external.shared::Detail\n"
        "type alias SharedDetail 0\n"
        "alias SharedDetail ExternalDetail external.shared::Detail\n"
        "constant ANSWER UInt32 UInt32 (40 + 2)\n"
        "constant STATUS_POINTER Pointer<UInt32> Pointer<UInt32> Pointer<UInt32>(0x4000_1000)\n"
        "function transform 1 Value 1 values shared.View<Value> Result<Value> async unsafe 1 Value 2 Reader Shareable\n"
    );
    auto parsed = orison::semantics::parse_package_interface(serialized);
    assert(!parsed.has_error());
    assert(parsed.package_interface.has_value());
    assert(orison::semantics::serialize_package_interface(*parsed.package_interface) == serialized);
    assert(parsed.package_interface->exported_functions.size() == 1);
    assert(parsed.package_interface->exported_functions.front().is_async);
    assert(parsed.package_interface->exported_functions.front().is_unsafe);
    assert(parsed.package_interface->exported_functions.front().where_constraints.size() == 1);
    assert(parsed.package_interface->exported_constants.size() == 2);
    auto const pair_cleanup_symbol = orison::semantics::owned_cleanup_abi_symbol_name(
        producer.package_name,
        "Pair<UInt32,UInt64>"
    );
    auto cleanup_package_interface = orison::semantics::build_package_interface(
        producer,
        {
            orison::semantics::OwnedCleanupLoweringAuthorization {
                .site = {
                    .source_type_name = "Pair<UInt32,UInt64>",
                    .abi_symbol_name = pair_cleanup_symbol,
                    .owner_name = "items.element",
                },
                .semantic_resolved = true,
                .compiler_intrinsic_owned_cleanup = true,
                .authorized = true,
            },
        }
    );
    assert(cleanup_package_interface.exported_owned_cleanups.size() == 1);
    assert(
        cleanup_package_interface.exported_owned_cleanups.front().source_type_name ==
        "Pair<UInt32,UInt64>"
    );
    auto cleanup_interface_text = orison::semantics::serialize_package_interface(
        cleanup_package_interface
    );
    assert(
        cleanup_interface_text.find(
            "cleanup Pair<UInt32,UInt64> " + pair_cleanup_symbol + "\n"
        ) != std::string::npos
    );
    auto parsed_cleanup_interface = orison::semantics::parse_package_interface(
        cleanup_interface_text
    );
    assert(!parsed_cleanup_interface.has_error());
    assert(parsed_cleanup_interface.package_interface.has_value());
    assert(parsed_cleanup_interface.package_interface->exported_owned_cleanups.size() == 1);
    auto cleanup_consumer = orison::syntax::ModuleSyntax {};
    cleanup_consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Pair",
        .alias = "ExternalPair",
        .from_package = "external.types",
    });
    auto imported_cleanups = orison::semantics::resolve_imported_owned_cleanup_declarations(
        cleanup_consumer,
        {*parsed_cleanup_interface.package_interface}
    );
    assert(imported_cleanups.size() == 1);
    assert(imported_cleanups.front().local_source_type_name == "ExternalPair<UInt32,UInt64>");
    assert(imported_cleanups.front().abi_symbol_name == pair_cleanup_symbol);
    auto dependency_producer = orison::syntax::ModuleSyntax {};
    dependency_producer.package_name = "external.cleanupsource";
    dependency_producer.records.push_back(orison::syntax::RecordSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Payload",
        .fields = {
            orison::syntax::FieldSyntax {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "values",
                .type = {
                    .name = "DynamicArray",
                    .generic_arguments = {{.name = "UInt32"}},
                },
            },
        },
    });
    auto dependency_producer_interface = orison::semantics::build_package_interface(
        dependency_producer
    );
    auto dependency_facade = orison::syntax::ModuleSyntax {};
    dependency_facade.package_name = "external.cleanupfacade";
    dependency_facade.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Payload",
        .from_package = "external.cleanupsource",
    });
    dependency_facade.records.push_back(orison::syntax::RecordSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Envelope",
        .fields = {
            orison::syntax::FieldSyntax {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "payload",
                .type = {.name = "Payload"},
            },
        },
    });
    auto dependency_facade_interface = orison::semantics::build_package_interface(
        dependency_facade
    );
    auto dependency_consumer = orison::syntax::ModuleSyntax {};
    dependency_consumer.imports.push_back(orison::syntax::ImportSyntax {
        .line = 7,
        .name = "Envelope",
        .from_package = "external.cleanupfacade",
    });
    auto imported_dependencies = orison::semantics::resolve_imported_aggregate_declarations(
        dependency_consumer,
        {dependency_producer_interface, dependency_facade_interface}
    );
    assert(imported_dependencies.records.size() == 2);
    assert(imported_dependencies.records[0].name == "Envelope");
    assert(imported_dependencies.records[1].name.starts_with("__orison_dependency_"));
    assert(
        imported_dependencies.records[0].fields[0].type.name ==
        imported_dependencies.records[1].name
    );
    assert(imported_dependencies.records[1].fields[0].type.name == "DynamicArray");

    auto missing_dependency = orison::semantics::resolve_imported_aggregate_declarations(
        dependency_consumer,
        {dependency_facade_interface}
    );
    assert(missing_dependency.has_error());
    assert(missing_dependency.error_line == 7);
    assert(
        missing_dependency.error_message ==
        "package interface for transitive aggregate dependency 'external.cleanupsource::Payload' is unavailable"
    );
    auto incomplete_dependency_interface = dependency_producer_interface;
    incomplete_dependency_interface.exported_type_declarations.clear();
    auto missing_dependency_declaration =
        orison::semantics::resolve_imported_aggregate_declarations(
            dependency_consumer,
            {incomplete_dependency_interface, dependency_facade_interface}
        );
    assert(missing_dependency_declaration.has_error());
    assert(missing_dependency_declaration.error_line == 7);
    assert(
        missing_dependency_declaration.error_message ==
        "transitive aggregate dependency 'external.cleanupsource::Payload' is unavailable from package interface metadata"
    );

    auto collision_left_interface = dependency_producer_interface;
    collision_left_interface.package_name = "external.collisionleft";
    auto collision_right_interface = dependency_producer_interface;
    collision_right_interface.package_name = "external.collisionright";
    auto collision_facade = orison::syntax::ModuleSyntax {};
    collision_facade.package_name = "external.collisionfacade";
    collision_facade.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Payload",
        .alias = "LeftPayload",
        .from_package = "external.collisionleft",
    });
    collision_facade.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Payload",
        .alias = "RightPayload",
        .from_package = "external.collisionright",
    });
    collision_facade.records.push_back(orison::syntax::RecordSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Envelope",
        .fields = {
            orison::syntax::FieldSyntax {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "left",
                .type = {.name = "LeftPayload"},
            },
            orison::syntax::FieldSyntax {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "right",
                .type = {.name = "RightPayload"},
            },
        },
    });
    auto collision_facade_interface = orison::semantics::build_package_interface(collision_facade);
    auto collision_consumer = orison::syntax::ModuleSyntax {};
    collision_consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Envelope",
        .from_package = "external.collisionfacade",
    });
    auto collision_dependencies = orison::semantics::resolve_imported_aggregate_declarations(
        collision_consumer,
        {collision_left_interface, collision_right_interface, collision_facade_interface}
    );
    assert(collision_dependencies.records.size() == 3);
    assert(collision_dependencies.records[0].name == "Envelope");
    assert(collision_dependencies.records[1].name.starts_with("__orison_dependency_"));
    assert(collision_dependencies.records[2].name.starts_with("__orison_dependency_"));
    assert(collision_dependencies.records[1].name != collision_dependencies.records[2].name);
    assert(
        collision_dependencies.records[0].fields[0].type.name ==
        collision_dependencies.records[1].name
    );
    assert(
        collision_dependencies.records[0].fields[1].type.name ==
        collision_dependencies.records[2].name
    );
    auto const colliding_dependency_name = collision_dependencies.records[1].name;
    collision_consumer.records.push_back(orison::syntax::RecordSyntax {
        .name = colliding_dependency_name,
    });
    collision_consumer.records.push_back(orison::syntax::RecordSyntax {
        .name = colliding_dependency_name + "_1",
    });
    auto collision_safe_dependencies = orison::semantics::resolve_imported_aggregate_declarations(
        collision_consumer,
        {collision_left_interface, collision_right_interface, collision_facade_interface}
    );
    assert(collision_safe_dependencies.records.size() == 3);
    assert(collision_safe_dependencies.records[1].name == colliding_dependency_name + "_2");
    assert(
        collision_safe_dependencies.records[0].fields[0].type.name ==
        collision_safe_dependencies.records[1].name
    );
    assert(collision_safe_dependencies.records[2].name == collision_dependencies.records[2].name);
    auto imported_constant = orison::semantics::ImportedConstantDeclaration {
        .package_name = "external.types",
        .declaration_name = "ANSWER",
        .local_name = "ExternalAnswer",
        .type = {.name = "UInt32"},
        .initializer_text = parsed.package_interface->exported_constants.front().initializer_text,
    };
    auto materialized_constant = orison::semantics::materialize_imported_constant(imported_constant);
    assert(materialized_constant.has_value());
    assert(materialized_constant->name == "ExternalAnswer");
    assert(materialized_constant->initializer.kind == orison::syntax::ExpressionKind::binary);
    auto imported_pointer = orison::semantics::ImportedConstantDeclaration {
        .package_name = "external.types",
        .declaration_name = "STATUS_POINTER",
        .local_name = "ExternalStatusPointer",
        .type = parsed.package_interface->exported_constants[1].type,
        .initializer_text = parsed.package_interface->exported_constants[1].initializer_text,
    };
    auto materialized_pointer = orison::semantics::materialize_imported_constant(imported_pointer);
    assert(materialized_pointer.has_value());
    assert(materialized_pointer->initializer.left->text == "Pointer");
    assert(materialized_pointer->initializer.left->generic_arguments.size() == 1);
    assert(materialized_pointer->initializer.left->generic_arguments.front().name == "UInt32");

    auto empty = orison::semantics::parse_package_interface("");
    assert(empty.has_error());
    assert(empty.error_message == "package interface is empty");
    auto unsupported_version = orison::semantics::parse_package_interface(
        "orison-package-interface 2\npackage external.types\n"
    );
    assert(unsupported_version.has_error());
    assert(unsupported_version.error_message == "unsupported package interface version '2'");
    auto unknown_kind = orison::semantics::parse_package_interface(
        "orison-package-interface 1\npackage external.types\ntype unknown Pair 2 Left Right\n"
    );
    assert(unknown_kind.has_error());
    assert(unknown_kind.error_message == "unknown package interface type kind 'unknown' at line 3");
    auto invalid_arity = orison::semantics::parse_package_interface(
        "orison-package-interface 1\npackage external.types\ntype record Pair two\n"
    );
    assert(invalid_arity.has_error());
    assert(invalid_arity.error_message == "invalid package interface generic arity 'two' at line 3");
    auto duplicate = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.types\n"
        "type record Pair 2 Left Right\n"
        "type choice Pair 1 Value\n"
    );
    assert(duplicate.has_error());
    assert(duplicate.error_message == "duplicate package interface type declaration 'Pair' at line 4");
    auto invalid_field = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.types\n"
        "type record Pair 2 Left Right\n"
        "field Pair first View< View<\n"
    );
    assert(invalid_field.has_error());
    assert(invalid_field.error_message == "invalid package interface field declaration at line 4");
    auto missing_alias_target = orison::semantics::parse_package_interface(
        "orison-package-interface 1\npackage external.types\ntype alias Identifier 0\n"
    );
    assert(missing_alias_target.has_error());
    assert(missing_alias_target.error_message == "package interface alias 'Identifier' is missing its target");
    auto invalid_function = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.types\n"
        "function transform 0 1 value UInt32 UInt32 sometimes safe 0\n"
    );
    assert(invalid_function.has_error());
    assert(invalid_function.error_message == "invalid package interface function declaration at line 3");
    auto invalid_constant = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.types\n"
        "constant ANSWER UInt32 UInt32\n"
    );
    assert(invalid_constant.has_error());
    auto duplicate_cleanup = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.cleanup\n"
        "type record Payload 0\n"
        "cleanup Payload __orison_owned_cleanup.Payload.external.cleanup\n"
        "cleanup Payload __orison_owned_cleanup.Payload.external.cleanup\n"
    );
    assert(duplicate_cleanup.has_error());
    assert(
        duplicate_cleanup.error_message ==
        "invalid package interface cleanup declaration at line 5"
    );
    auto invalid_cleanup_symbol = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.cleanup\n"
        "type record Payload 0\n"
        "cleanup Payload arbitrary_symbol\n"
    );
    assert(invalid_cleanup_symbol.has_error());
    assert(
        invalid_cleanup_symbol.error_message ==
        "invalid package interface cleanup declaration at line 4"
    );
    auto unknown_cleanup_type = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.cleanup\n"
        "cleanup Missing __orison_owned_cleanup.Missing.external.cleanup\n"
    );
    assert(unknown_cleanup_type.has_error());
    assert(
        unknown_cleanup_type.error_message ==
        "invalid package interface cleanup declaration at line 3"
    );
    assert(invalid_constant.error_message == "invalid package interface constant declaration at line 3");

    auto specialization_requests = std::vector<orison::semantics::GenericFunctionSpecializationRequest> {
        {
            .package_name = "external.generics",
            .declaration_name = "choose",
            .type_arguments = {{.name = "UInt32"}},
        },
        {
            .package_name = "external.generics",
            .declaration_name = "combine",
            .type_arguments = {
                {
                    .name = "DynamicArray",
                    .generic_arguments = {{.name = "ExternalPair"}},
                },
                {.name = "UInt64"},
            },
            .type_identities = {
                {
                    .declaration_name = "DynamicArray",
                    .generic_arguments = {{
                        .package_name = "external.types",
                        .declaration_name = "Pair",
                    }},
                },
                {.declaration_name = "UInt64"},
            },
        },
        {
            .package_name = "external.generics",
            .declaration_name = "choose",
            .type_arguments = {{.name = "UInt32"}},
        },
    };
    auto serialized_specialization_requests =
        orison::semantics::serialize_generic_function_specialization_requests(specialization_requests);
    assert(
        serialized_specialization_requests ==
        "orison-specialization-requests 1\n"
        "request external.generics choose 1 UInt32 UInt32\n"
        "request external.generics combine 2 DynamicArray<Pair> "
            "DynamicArray<external.types::Pair> UInt64 UInt64\n"
    );
    auto parsed_specialization_requests =
        orison::semantics::parse_generic_function_specialization_requests(
            serialized_specialization_requests
        );
    assert(!parsed_specialization_requests.has_error());
    assert(parsed_specialization_requests.requests.size() == 2);
    assert(parsed_specialization_requests.requests[1].type_identities[0].generic_arguments[0].package_name ==
        "external.types");
    assert(
        orison::semantics::serialize_generic_function_specialization_requests(
            parsed_specialization_requests.requests
        ) == serialized_specialization_requests
    );

    auto empty_specialization_requests =
        orison::semantics::parse_generic_function_specialization_requests("");
    assert(empty_specialization_requests.has_error());
    assert(
        empty_specialization_requests.error_message ==
        "specialization request artifact is empty"
    );
    auto unsupported_specialization_request_version =
        orison::semantics::parse_generic_function_specialization_requests(
            "orison-specialization-requests 2\n"
        );
    assert(unsupported_specialization_request_version.has_error());
    assert(
        unsupported_specialization_request_version.error_message ==
        "unsupported specialization request version '2'"
    );
    auto invalid_specialization_request_count =
        orison::semantics::parse_generic_function_specialization_requests(
            "orison-specialization-requests 1\n"
            "request external.generics choose 0\n"
        );
    assert(invalid_specialization_request_count.has_error());
    assert(
        invalid_specialization_request_count.error_message ==
        "invalid specialization request type argument count at line 2"
    );
    auto invalid_specialization_request_type =
        orison::semantics::parse_generic_function_specialization_requests(
            "orison-specialization-requests 1\n"
            "request external.generics choose 1 View< UInt32\n"
        );
    assert(invalid_specialization_request_type.has_error());
    assert(
        invalid_specialization_request_type.error_message ==
        "invalid specialization request type at line 2"
    );
    auto duplicate_specialization_request =
        orison::semantics::parse_generic_function_specialization_requests(
            "orison-specialization-requests 1\n"
            "request external.generics choose 1 UInt32 UInt32\n"
            "request external.generics choose 1 UInt32 UInt32\n"
        );
    assert(duplicate_specialization_request.has_error());
    assert(
        duplicate_specialization_request.error_message ==
        "duplicate specialization request at line 3"
    );

    auto consumer = orison::syntax::ModuleSyntax {};
    consumer.package_name = "demo.consumer";
    consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Pair",
        .alias = "ExternalPair",
        .from_package = "external.types",
    });
    consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Result",
        .alias = "ExternalResult",
        .from_package = "external.types",
    });
    consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "SharedDetail",
        .alias = "ExternalSharedDetail",
        .from_package = "external.types",
    });
    consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Identifier",
        .alias = "ExternalIdentifier",
        .from_package = "external.types",
    });
    consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "transform",
        .alias = "external_transform",
        .from_package = "external.types",
    });
    consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Missing",
        .from_package = "external.types",
    });
    consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Pair",
        .from_package = "unrelated.types",
    });
    consumer.functions.push_back(orison::syntax::FunctionSyntax {
        .line = 4,
        .name = "consume",
        .parameters = {
            orison::syntax::ParameterSyntax {
                .line = 4,
                .name = "value",
                .type = {
                    .name = "ExternalPair",
                    .generic_arguments = {{.name = "UInt32"}},
                },
            },
        },
        .return_type = {.name = "Unit"},
    });

    auto shared_interface = orison::semantics::PackageInterface {
        .package_name = "external.shared",
        .exported_type_declarations = {{
            .kind = orison::semantics::PackageTypeDeclarationKind::record,
            .name = "Detail",
            .public_record_fields = {{
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "value",
                .type = {.name = "UInt32"},
            }},
        }},
    };
    auto available_interfaces = std::vector<orison::semantics::PackageInterface> {
        package_interface,
        shared_interface,
    };
    auto imported_declarations = orison::semantics::resolve_imported_type_declarations(
        consumer,
        available_interfaces
    );
    assert(imported_declarations.size() == 4);
    assert(imported_declarations.front().package_name == "external.types");
    assert(imported_declarations.front().declaration_name == "Pair");
    assert(imported_declarations.front().local_name == "ExternalPair");
    assert(imported_declarations.front().generic_arity == 2);
    auto imported_identifier = std::ranges::find_if(
        imported_declarations,
        [](orison::semantics::ImportedTypeDeclarationMetadata const& declaration) {
            return declaration.local_name == "ExternalIdentifier";
        }
    );
    assert(imported_identifier != imported_declarations.end());
    assert(imported_identifier->lowering_alias_target.has_value());
    assert(imported_identifier->lowering_alias_target->name == "UInt64");

    auto maybe_record_interface = orison::semantics::parse_package_interface(
        "orison-package-interface 1\n"
        "package external.maybe_record\n"
        "type record Detail 0\n"
        "field Detail value UInt32 UInt32\n"
        "type choice Maybe 1 T\n"
        "variant Maybe Some 1 value T T\n"
        "variant Maybe Empty 0\n"
        "type alias PublicMaybeDetail 0\n"
        "alias PublicMaybeDetail Maybe<Detail> external.maybe_record::Maybe<external.maybe_record::Detail>\n"
    );
    assert(!maybe_record_interface.has_error());
    auto maybe_record_consumer = orison::syntax::ModuleSyntax {};
    maybe_record_consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "Detail",
        .alias = "ExternalDetailRecord",
        .from_package = "external.maybe_record",
    });
    maybe_record_consumer.imports.push_back(orison::syntax::ImportSyntax {
        .name = "PublicMaybeDetail",
        .alias = "ExternalMaybeDetail",
        .from_package = "external.maybe_record",
    });
    auto maybe_record_imports = orison::semantics::resolve_imported_type_declarations(
        maybe_record_consumer,
        {*maybe_record_interface.package_interface}
    );
    auto maybe_record_alias = std::ranges::find_if(
        maybe_record_imports,
        [](orison::semantics::ImportedTypeDeclarationMetadata const& declaration) {
            return declaration.local_name == "ExternalMaybeDetail";
        }
    );
    assert(maybe_record_alias != maybe_record_imports.end());
    assert(maybe_record_alias->lowering_alias_target.has_value());
    assert(maybe_record_alias->lowering_alias_target->name == "Maybe");
    assert(maybe_record_alias->lowering_alias_target->generic_arguments.size() == 1);
    assert(maybe_record_alias->lowering_alias_target->generic_arguments.front().name == "ExternalDetailRecord");

    auto concrete_alias_producer = orison::syntax::ModuleSyntax {};
    concrete_alias_producer.package_name = "external.concrete_aliases";
    concrete_alias_producer.records.push_back(orison::syntax::RecordSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Pair",
        .generic_parameters = {"Left", "Right"},
        .fields = {
            {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "first",
                .type = {.name = "Left"},
            },
            {
                .visibility = orison::syntax::Visibility::public_visibility,
                .name = "second",
                .type = {.name = "Right"},
            },
        },
    });
    concrete_alias_producer.choices.push_back(orison::syntax::ChoiceSyntax {
        .visibility = orison::syntax::Visibility::public_visibility,
        .name = "Result",
        .generic_parameters = {"Value"},
        .variants = {
            {
                .name = "Value",
                .payloads = {{.name = "value", .type = {.name = "Value"}}},
            },
            {.name = "Empty"},
        },
    });
    concrete_alias_producer.type_aliases = {
        {
            .visibility = orison::syntax::Visibility::public_visibility,
            .name = "WordPair",
            .aliased_type = {
                .name = "Pair",
                .generic_arguments = {{.name = "UInt32"}, {.name = "UInt64"}},
            },
        },
        {
            .visibility = orison::syntax::Visibility::public_visibility,
            .name = "WordResult",
            .aliased_type = {
                .name = "Result",
                .generic_arguments = {{.name = "UInt16"}},
            },
        },
    };
    auto concrete_alias_interface =
        orison::semantics::build_package_interface(concrete_alias_producer);
    auto concrete_alias_consumer = orison::syntax::ModuleSyntax {};
    concrete_alias_consumer.imports = {
        {.name = "WordPair", .from_package = "external.concrete_aliases"},
        {.name = "WordResult", .from_package = "external.concrete_aliases"},
    };
    auto concrete_alias_aggregates = orison::semantics::resolve_imported_aggregate_declarations(
        concrete_alias_consumer,
        {concrete_alias_interface}
    );
    assert(!concrete_alias_aggregates.has_error());
    assert(concrete_alias_aggregates.records.size() == 1);
    assert(concrete_alias_aggregates.records.front().name == "WordPair");
    assert(concrete_alias_aggregates.records.front().generic_parameters.empty());
    assert(concrete_alias_aggregates.records.front().fields.size() == 2);
    assert(concrete_alias_aggregates.records.front().fields[0].type.name == "UInt32");
    assert(concrete_alias_aggregates.records.front().fields[1].type.name == "UInt64");
    assert(concrete_alias_aggregates.choices.size() == 1);
    assert(concrete_alias_aggregates.choices.front().name == "WordResult");
    assert(concrete_alias_aggregates.choices.front().generic_parameters.empty());
    assert(concrete_alias_aggregates.choices.front().variants.size() == 2);
    assert(
        concrete_alias_aggregates.choices.front().variants.front().payloads.front().type.name ==
        "UInt16"
    );
    auto invalid_concrete_alias_interface = concrete_alias_interface;
    auto invalid_word_pair = std::ranges::find_if(
        invalid_concrete_alias_interface.exported_type_declarations,
        [](orison::semantics::PackageTypeDeclaration const& declaration) {
            return declaration.name == "WordPair";
        }
    );
    assert(invalid_word_pair != invalid_concrete_alias_interface.exported_type_declarations.end());
    assert(invalid_word_pair->aliased_type_identity.has_value());
    invalid_word_pair->aliased_type_identity->generic_arguments.pop_back();
    concrete_alias_consumer.imports.front().line = 23;
    auto invalid_concrete_alias = orison::semantics::resolve_imported_aggregate_declarations(
        concrete_alias_consumer,
        {invalid_concrete_alias_interface}
    );
    assert(invalid_concrete_alias.has_error());
    assert(invalid_concrete_alias.error_line == 23);
    assert(
        invalid_concrete_alias.error_message ==
        "imported aggregate alias target 'external.concrete_aliases::Pair' supplies 1 type arguments; "
        "declaration requires 2"
    );

    auto imported_aggregates = orison::semantics::resolve_imported_aggregate_declarations(
        consumer,
        available_interfaces
    );
    assert(!imported_aggregates.has_error());
    assert(imported_aggregates.records.size() == 3);
    assert(imported_aggregates.records.front().name == "ExternalPair");
    assert(imported_aggregates.records.front().generic_parameters == std::vector<std::string>({"Left", "Right"}));
    assert(imported_aggregates.records.front().fields.size() == 2);
    assert(imported_aggregates.records.front().fields.front().name == "first");
    auto hidden_detail = std::ranges::find_if(
        imported_aggregates.records,
        [](orison::syntax::RecordSyntax const& record) {
            return record.name.starts_with("__orison_dependency_");
        }
    );
    assert(hidden_detail != imported_aggregates.records.end());
    auto explicit_detail = std::ranges::find_if(
        imported_aggregates.records,
        [](orison::syntax::RecordSyntax const& record) {
            return record.name == "ExternalSharedDetail";
        }
    );
    assert(explicit_detail != imported_aggregates.records.end());
    assert(explicit_detail->fields.size() == 1);
    assert(explicit_detail->fields.front().name == "value");
    assert(imported_aggregates.choices.size() == 1);
    assert(imported_aggregates.choices.front().name == "ExternalResult");
    assert(imported_aggregates.choices.front().variants.size() == 2);

    auto cyclic_interface = orison::semantics::PackageInterface {
        .package_name = "external.cyclic",
        .exported_type_declarations = {
            {
                .kind = orison::semantics::PackageTypeDeclarationKind::type_alias,
                .name = "First",
                .aliased_type = orison::syntax::TypeSyntax {.name = "Second"},
                .aliased_type_identity = orison::semantics::GenericSpecializationTypeIdentity {
                    .package_name = "external.cyclic",
                    .declaration_name = "Second",
                },
            },
            {
                .kind = orison::semantics::PackageTypeDeclarationKind::type_alias,
                .name = "Second",
                .aliased_type = orison::syntax::TypeSyntax {.name = "First"},
                .aliased_type_identity = orison::semantics::GenericSpecializationTypeIdentity {
                    .package_name = "external.cyclic",
                    .declaration_name = "First",
                },
            },
        },
    };
    auto cyclic_consumer = orison::syntax::ModuleSyntax {};
    cyclic_consumer.imports.push_back(orison::syntax::ImportSyntax {
        .line = 13,
        .name = "First",
        .from_package = "external.cyclic",
    });
    auto cyclic_imported_declarations = orison::semantics::resolve_imported_type_declarations(
        cyclic_consumer,
        {cyclic_interface}
    );
    assert(cyclic_imported_declarations.size() == 1);
    assert(!cyclic_imported_declarations.front().lowering_alias_target.has_value());
    auto cyclic_aggregates = orison::semantics::resolve_imported_aggregate_declarations(
        cyclic_consumer,
        {cyclic_interface}
    );
    assert(cyclic_aggregates.has_error());
    assert(cyclic_aggregates.error_line == 13);
    assert(
        cyclic_aggregates.error_message ==
        "imported aggregate alias cycle includes 'external.cyclic::First'"
    );
    assert(cyclic_aggregates.records.empty());
    assert(cyclic_aggregates.choices.empty());

    auto missing_alias_target_interface = orison::semantics::PackageInterface {
        .package_name = "external.alias",
        .exported_type_declarations = {
            {
                .kind = orison::semantics::PackageTypeDeclarationKind::type_alias,
                .name = "PublicPayload",
                .aliased_type = orison::syntax::TypeSyntax {.name = "Payload"},
                .aliased_type_identity = orison::semantics::GenericSpecializationTypeIdentity {
                    .package_name = "external.missing",
                    .declaration_name = "Payload",
                },
            },
        },
    };
    auto missing_alias_target_consumer = orison::syntax::ModuleSyntax {};
    missing_alias_target_consumer.imports.push_back(orison::syntax::ImportSyntax {
        .line = 17,
        .name = "PublicPayload",
        .from_package = "external.alias",
    });
    auto missing_alias_target_interface_result =
        orison::semantics::resolve_imported_aggregate_declarations(
            missing_alias_target_consumer,
            {missing_alias_target_interface}
        );
    assert(missing_alias_target_interface_result.has_error());
    assert(missing_alias_target_interface_result.error_line == 17);
    assert(
        missing_alias_target_interface_result.error_message ==
        "package interface for imported aggregate alias target 'external.missing::Payload' is unavailable"
    );
    auto missing_alias_target_declaration_result =
        orison::semantics::resolve_imported_aggregate_declarations(
            missing_alias_target_consumer,
            {
                missing_alias_target_interface,
                orison::semantics::PackageInterface {.package_name = "external.missing"},
            }
        );
    assert(missing_alias_target_declaration_result.has_error());
    assert(missing_alias_target_declaration_result.error_line == 17);
    assert(
        missing_alias_target_declaration_result.error_message ==
        "imported aggregate alias target 'external.missing::Payload' is unavailable from package interface metadata"
    );

    auto validated_imports = orison::syntax::ModuleSyntax {};
    validated_imports.imports = {
        {.line = 19, .name = "Payload", .from_package = "external.validated"},
        {.line = 20, .name = "make_payload", .from_package = "external.validated"},
        {.line = 21, .name = "DEFAULT_PAYLOAD", .from_package = "external.validated"},
    };
    auto validated_interface = orison::semantics::PackageInterface {
        .package_name = "external.validated",
        .exported_type_declarations = {{.name = "Payload"}},
        .exported_functions = {{.name = "make_payload"}},
        .exported_constants = {{.name = "DEFAULT_PAYLOAD"}},
    };
    auto valid_imports = orison::semantics::validate_package_imports(
        validated_imports,
        {validated_interface}
    );
    assert(!valid_imports.has_error());
    auto missing_import_package = orison::semantics::validate_package_imports(
        validated_imports,
        {}
    );
    assert(missing_import_package.has_error());
    assert(missing_import_package.error_line == 19);
    assert(
        missing_import_package.error_message ==
        "package interface for import 'external.validated::Payload' is unavailable"
    );
    validated_interface.exported_functions.clear();
    auto missing_import_declaration = orison::semantics::validate_package_imports(
        validated_imports,
        {validated_interface}
    );
    assert(missing_import_declaration.has_error());
    assert(missing_import_declaration.error_line == 20);
    assert(
        missing_import_declaration.error_message ==
        "import 'external.validated::make_payload' is unavailable from package interface metadata"
    );

    auto imported_functions = orison::semantics::resolve_imported_function_declarations(
        consumer,
        available_interfaces
    );
    assert(imported_functions.size() == 1);
    assert(imported_functions.front().package_name == "external.types");
    assert(imported_functions.front().declaration_name == "transform");
    assert(imported_functions.front().local_name == "external_transform");
    assert(imported_functions.front().declaration.generic_parameters == std::vector<std::string>({"Value"}));
    assert(imported_functions.front().declaration.parameters.size() == 1);
    assert(imported_functions.front().declaration.return_type.name == "ExternalResult");
    assert(imported_functions.front().declaration.return_type.generic_arguments.front().name == "Value");
    assert(imported_functions.front().declaration.is_async);
    assert(imported_functions.front().declaration.is_unsafe);
    assert(imported_functions.front().declaration.where_constraints.size() == 1);

    auto analysis = orison::semantics::ModuleSemanticAnalyzer {}.analyze(
        consumer,
        orison::semantics::SemanticAnalysisOptions {
            .imported_type_declarations = imported_declarations,
        }
    );
    assert(analysis.has_errors());
    assert(
        analysis.render("consumer.or").find(
            "type 'ExternalPair<UInt32>' supplies 1 type argument; type 'ExternalPair' requires 2"
        ) != std::string::npos
    );
}
