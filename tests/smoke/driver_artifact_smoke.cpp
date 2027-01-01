#include "orison/driver/compiler_app.hpp"
#include "orison/link/host_linker.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

void write_fixture(
    std::filesystem::path const& path,
    std::string_view package_name,
    std::initializer_list<std::string_view> lines
) {
    std::ofstream output(path);
    output << "package " << package_name << "\n";
    for (auto line : lines) {
        output << line << "\n";
    }
}

auto run_emit_object(
    orison::driver::CompilerApp const& app,
    std::filesystem::path const& source_path,
    std::filesystem::path const& output_path
) -> orison::driver::CompileResult {
    auto source_path_text = source_path.string();
    auto output_path_text = output_path.string();
    std::array<char const*, 5> argv {
        "orisonc",
        "--emit-object",
        source_path_text.c_str(),
        "-o",
        output_path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

auto run_emit_package_interface(
    orison::driver::CompilerApp const& app,
    std::filesystem::path const& source_path,
    std::filesystem::path const& output_path
) -> orison::driver::CompileResult {
    auto source_path_text = source_path.string();
    auto output_path_text = output_path.string();
    std::array<char const*, 5> argv {
        "orisonc",
        "--emit-package-interface",
        source_path_text.c_str(),
        "-o",
        output_path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

auto run_emit_specialization_requests(
    orison::driver::CompilerApp const& app,
    std::filesystem::path const& package_interface_path,
    std::filesystem::path const& source_path,
    std::filesystem::path const& output_path
) -> orison::driver::CompileResult {
    auto package_interface_path_text = package_interface_path.string();
    auto source_path_text = source_path.string();
    auto output_path_text = output_path.string();
    std::array<char const*, 7> argv {
        "orisonc",
        "--package-interface",
        package_interface_path_text.c_str(),
        "--emit-specialization-requests",
        source_path_text.c_str(),
        "-o",
        output_path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

auto run_build(
    orison::driver::CompilerApp const& app,
    std::filesystem::path const& source_path,
    std::filesystem::path const& output_path
) -> orison::driver::CompileResult {
    auto source_path_text = source_path.string();
    auto output_path_text = output_path.string();
    std::array<char const*, 5> argv {
        "orisonc",
        "--build",
        source_path_text.c_str(),
        "-o",
        output_path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

auto run_build_plan(
    orison::driver::CompilerApp const& app,
    std::filesystem::path const& plan_path,
    std::filesystem::path const& output_path
) -> orison::driver::CompileResult {
    auto plan_path_text = plan_path.string();
    auto output_path_text = output_path.string();
    std::array<char const*, 5> argv {
        "orisonc",
        "--build-plan",
        plan_path_text.c_str(),
        "-o",
        output_path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

auto run_program(orison::driver::CompilerApp const& app, std::filesystem::path const& source_path)
    -> orison::driver::CompileResult {
    auto source_path_text = source_path.string();
    std::array<char const*, 3> argv {
        "orisonc",
        "run",
        source_path_text.c_str()
    };
    return app.run(std::span<char const* const>(argv.data(), argv.size()));
}

void assert_success_with_empty_stdout(orison::driver::CompileResult const& result) {
    if (result.exit_code != 0 || !result.stdout_text.empty() || !result.stderr_text.empty()) {
        std::cerr << result.stderr_text << result.stdout_text;
    }
    assert(result.exit_code == 0);
    assert(result.stdout_text.empty());
    assert(result.stderr_text.empty());
}

void assert_result_with_empty_output(orison::driver::CompileResult const& result, int expected_exit_code) {
    assert(result.exit_code == expected_exit_code);
    assert(result.stdout_text.empty());
    assert(result.stderr_text.empty());
}

}  // namespace

auto main() -> int {
    auto original_temp_root = std::filesystem::temp_directory_path();
    auto smoke_temp_root =
        original_temp_root / ("orison_driver_artifact_smoke_" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::remove_all(smoke_temp_root);
    std::filesystem::create_directories(smoke_temp_root);
    auto smoke_temp_root_text = smoke_temp_root.string();
    assert(::setenv("TMPDIR", smoke_temp_root_text.c_str(), 1) == 0);

    auto app = orison::driver::CompilerApp {};
    auto scalar_path = smoke_temp_root / "artifact_scalar.or";
    write_fixture(
        scalar_path,
        "demo.artifact",
        {
            "function main() -> UInt32",
            "    42 as UInt32",
        }
    );

    auto object_path = smoke_temp_root / "artifact_scalar.o";
    {
        auto stale_object = std::ofstream(object_path, std::ios::out | std::ios::binary);
        stale_object << "stale object";
    }
    auto object_result = run_emit_object(app, scalar_path, object_path);
    assert_success_with_empty_stdout(object_result);
    assert(std::filesystem::file_size(object_path) > 0);

    auto package_source_path = smoke_temp_root / "external_types.or";
    write_fixture(
        package_source_path,
        "external.types",
        {
            "public type Identifier = UInt64",
            "type InternalIdentifier = UInt64",
            "public record Pair<Left, Right>",
            "    public first: Left",
            "    public second: Right",
            "public choice Result<Value>",
            "    Ok(value: Value)",
            "public interface Reader",
            "    function read(this: shared This) -> UInt32",
            "const BASE: UInt32 = 40",
            "public const ANSWER: UInt32 = BASE + 2",
        }
    );
    auto package_interface_path = smoke_temp_root / "external_types.opi";
    {
        auto stale_interface = std::ofstream(package_interface_path);
        stale_interface << "stale interface\n";
    }
    auto package_interface_result = run_emit_package_interface(app, package_source_path, package_interface_path);
    assert_success_with_empty_stdout(package_interface_result);
    {
        auto input = std::ifstream(package_interface_path);
        auto contents = std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );
        assert(
            contents ==
            "orison-package-interface 1\n"
            "package external.types\n"
            "type alias Identifier 0\n"
            "alias Identifier UInt64 UInt64\n"
            "type record Pair 2 Left Right\n"
            "field Pair first Left Left\n"
            "field Pair second Right Right\n"
            "type interface Reader 0\n"
            "type choice Result 1 Value\n"
            "variant Result Ok 1 value Value Value\n"
            "constant ANSWER UInt32 UInt32 (40 + 2)\n"
        );
    }

    auto consumer_path = smoke_temp_root / "consumer.or";
    write_fixture(
        consumer_path,
        "demo.consumer",
        {
            "import",
            "    Pair from external.types",
            "function consume(value: Pair<UInt32>) -> Unit",
            "    return",
        }
    );
    auto package_interface_path_text = package_interface_path.string();
    auto consumer_path_text = consumer_path.string();
    std::array<char const*, 5> consume_interface_argv {
        "orisonc",
        "--package-interface",
        package_interface_path_text.c_str(),
        "--emit-llvm",
        consumer_path_text.c_str(),
    };
    auto consume_interface_result = app.run(
        std::span<char const* const>(consume_interface_argv.data(), consume_interface_argv.size())
    );
    assert(consume_interface_result.exit_code == 1);
    assert(consume_interface_result.stdout_text.empty());
    assert(
        consume_interface_result.stderr_text.find(
            "type 'Pair<UInt32>' supplies 1 type argument; type 'Pair' requires 2"
        ) != std::string::npos
    );

    auto constant_consumer_path = smoke_temp_root / "constant_consumer.or";
    write_fixture(
        constant_consumer_path,
        "demo.constantconsumer",
        {
            "import",
            "    ANSWER as ExternalAnswer from external.types",
            "function main() -> UInt32",
            "    ExternalAnswer - 42 as UInt32",
        }
    );
    auto constant_consumer_path_text = constant_consumer_path.string();
    auto constant_consumer_object_path = smoke_temp_root / "constant_consumer.o";
    auto constant_consumer_object_path_text = constant_consumer_object_path.string();
    std::array<char const*, 7> constant_consumer_object_argv {
        "orisonc",
        "--package-interface",
        package_interface_path_text.c_str(),
        "--emit-object",
        constant_consumer_path_text.c_str(),
        "-o",
        constant_consumer_object_path_text.c_str(),
    };
    auto constant_consumer_object_result = app.run(
        std::span<char const* const>(
            constant_consumer_object_argv.data(),
            constant_consumer_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(constant_consumer_object_result);
    auto constant_consumer_object_input = std::ifstream(
        constant_consumer_object_path,
        std::ios::in | std::ios::binary
    );
    auto constant_consumer_object = std::string(
        std::istreambuf_iterator<char>(constant_consumer_object_input),
        std::istreambuf_iterator<char>()
    );
    auto constant_consumer_objects = std::array<std::string_view, 1> {
        constant_consumer_object,
    };
    auto constant_consumer_executable_path = smoke_temp_root / "constant_consumer";
    auto constant_consumer_link = orison::link::HostLinker {}.link(
        constant_consumer_objects,
        constant_consumer_executable_path
    );
    assert(!constant_consumer_link.has_errors());
    assert(std::system(constant_consumer_executable_path.string().c_str()) == 0);

    auto fixtures = std::filesystem::path(ORISON_SOURCE_DIR) / "tests" / "fixtures";
    {
        auto provider = fixtures / "matrix_provider.or";
        auto consumer = fixtures / "matrix_consumer.or";
        auto interface_path = smoke_temp_root / "matrix.opi";
        auto requests = smoke_temp_root / "matrix.osr";
        assert_success_with_empty_stdout(run_emit_package_interface(app, provider, interface_path));
        assert_success_with_empty_stdout(run_emit_specialization_requests(app, interface_path, consumer, requests));
        auto input = std::ifstream(requests);
        auto contents = std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        assert(contents ==
            "orison-specialization-requests 1\n"
            "request tests.matrix_provider forward 1 Buffer tests.matrix_provider::Buffer\n"
            "request tests.matrix_provider lookup 1 Int32 Int32\n");

        std::array<char const*, 5> producer_args {
            "orisonc", "--specialization-requests", requests.c_str(), "--emit-llvm", provider.c_str()
        };
        auto producer_ir = app.run(producer_args);
        assert(producer_ir.exit_code == 0);
        auto outer = producer_ir.stdout_text.find("icmp ult i64 %i, 3");
        auto inner = producer_ir.stdout_text.find("icmp ult i64 %j, 2");
        assert(outer < inner && inner != std::string::npos);
        auto release = std::string {"call void @__orison_dynamic_array_deallocate(ptr "};
        assert(producer_ir.stdout_text.find(release) == std::string::npos);

        std::array<char const*, 5> args {
            "orisonc", "--package-interface", interface_path.c_str(), "--emit-llvm", consumer.c_str()
        };
        auto consumer_ir = app.run(args);
        assert(consumer_ir.exit_code == 0);
        auto const& ir = consumer_ir.stdout_text;
        auto count = std::size_t {0};
        for (auto pos = ir.find(release); pos != std::string::npos; pos = ir.find(release, pos + 1)) {
            ++count;
        }
        assert(count == 4);
        for (auto row : {"element0", "element1"}) {
            for (auto column : {"element0", "element1"}) {
                assert(ir.find(release + "%result." + row + "." + column + ".data.") != std::string::npos);
            }
        }
        auto moved = fixtures / "matrix_moved.or";
        args.back() = moved.c_str();
        auto moved_result = app.run(args);
        assert(moved_result.exit_code == 1);
        assert(moved_result.stderr_text.find(":12: error: use after move: source") != std::string::npos);
        auto mismatch = fixtures / "matrix_wrong_extent.or";
        args.back() = mismatch.c_str();
        auto mismatch_result = app.run(args);
        assert(mismatch_result.exit_code == 1);
        assert(mismatch_result.stderr_text.find(
            ":8: error: function argument 'matrix' type 'Array<Array<Int32, 3>, 3>' "
            "does not match declared type 'Array<Array<Int32, 2>, 3>'") != std::string::npos);

        auto executable = smoke_temp_root / "matrix_consumer";
        assert_success_with_empty_stdout(run_build_plan(app, fixtures / "matrix_packages.obp", executable));
        assert(std::system(executable.c_str()) == 0);

        auto facade = fixtures / "matrix_facade.or";
        auto client = fixtures / "matrix_client.or";
        auto facade_interface = smoke_temp_root / "facade.opi";
        auto client_requests = smoke_temp_root / "client.osr";
        std::array<char const*, 7> facade_args {
            "orisonc", "--package-interface", interface_path.c_str(),
            "--emit-package-interface", facade.c_str(), "-o", facade_interface.c_str()
        };
        assert_success_with_empty_stdout(app.run(facade_args));
        std::array<char const*, 9> request_args {
            "orisonc", "--package-interface", interface_path.c_str(), "--package-interface", facade_interface.c_str(),
            "--emit-specialization-requests", client.c_str(), "-o", client_requests.c_str()
        };
        assert_success_with_empty_stdout(app.run(request_args));
        auto client_input = std::ifstream(client_requests);
        auto client_contents = std::string(std::istreambuf_iterator<char>(client_input), std::istreambuf_iterator<char>());
        assert(client_contents ==
            "orison-specialization-requests 1\n"
            "request tests.matrix_facade relay 1 Buffer tests.matrix_provider::Buffer\n");

        std::array<char const*, 7> relay_args {
            "orisonc", "--package-interface", interface_path.c_str(), "--specialization-requests",
            client_requests.c_str(), "--emit-llvm", facade.c_str()
        };
        auto relay_ir = app.run(relay_args);
        assert(relay_ir.exit_code == 0);
        auto relay_symbol = "@__orison_fn.tests.matrix_facade.relay__tests_matrix_provider_Buffer(";
        assert(relay_ir.stdout_text.find(relay_symbol) != std::string::npos);
        assert(relay_ir.stdout_text.find(release) == std::string::npos);
        std::array<char const*, 7> client_args {
            "orisonc", "--package-interface", interface_path.c_str(), "--package-interface", facade_interface.c_str(),
            "--emit-llvm", client.c_str()
        };
        auto client_ir = app.run(client_args);
        assert(client_ir.exit_code == 0);
        auto const& text = client_ir.stdout_text;
        assert(text.find(std::string {"call [2 x [2 x %record.Cell]] "} + relay_symbol) != std::string::npos);
        count = 0;
        for (auto pos = text.find(release); pos != std::string::npos; pos = text.find(release, pos + 1)) {
            ++count;
        }
        assert(count == 4);
        for (auto row : {"element0", "element1"}) {
            for (auto column : {"element0", "element1"}) {
                assert(text.find(release + "%result." + row + "." + column + ".data.") != std::string::npos);
            }
        }
        auto moved_client = fixtures / "matrix_client_moved.or";
        client_args.back() = moved_client.c_str();
        auto client_error = app.run(client_args);
        assert(client_error.exit_code == 1);
        assert(client_error.stderr_text.find(":14: error: use after move: source") != std::string::npos);

        auto linked_client = smoke_temp_root / "matrix_client";
        assert_success_with_empty_stdout(run_build_plan(app, fixtures / "matrix_transitive.obp", linked_client));
        assert(std::system(linked_client.c_str()) == 0);

        assert_success_with_empty_stdout(run_emit_object(app, provider, smoke_temp_root / "matrix.o"));
        auto facade_object = smoke_temp_root / "facade.o";
        std::array<char const*, 9> object_args {
            "orisonc", "--package-interface", interface_path.c_str(), "--specialization-requests",
            client_requests.c_str(), "--emit-object", facade.c_str(), "-o", facade_object.c_str()
        };
        auto prebuilt_plan = smoke_temp_root / "matrix_prebuilt.obp";
        auto prebuilt_client = smoke_temp_root / "matrix_prebuilt";
        for (auto const& entry : {client, moved_client}) {
            auto package = "tests." + entry.stem().string();
            {
                auto plan = std::ofstream(prebuilt_plan);
                plan << "orison-build-plan 1\n"
                     << "entry " << package << "\n"
                     << "interface tests.matrix_provider matrix.opi\n"
                     << "object tests.matrix_provider matrix.o\n"
                     << "interface tests.matrix_facade facade.opi\n"
                     << "object tests.matrix_facade facade.o\n"
                     << "depends tests.matrix_facade tests.matrix_provider\n"
                     << "module " << package << " " << entry.string() << "\n";
            }
            if (entry == client) {
                std::array<char const*, 7> unspecialized_args {
                    "orisonc", "--package-interface", interface_path.c_str(),
                    "--emit-object", facade.c_str(), "-o", facade_object.c_str()
                };
                assert_success_with_empty_stdout(app.run(unspecialized_args));
                auto missing = run_build_plan(app, prebuilt_plan, prebuilt_client);
                assert(missing.exit_code == 1);
                assert(missing.stdout_text.empty());
                assert(missing.stderr_text ==
                    "error: prebuilt package 'tests.matrix_facade' is missing specialization "
                    "'relay<tests.matrix_provider.Buffer>' in '" + facade_object.string() +
                    "'; rebuild the object with --specialization-requests <file> or use a source module\n");
                assert(!std::filesystem::exists(prebuilt_client));

                assert_success_with_empty_stdout(app.run(object_args));
                assert_success_with_empty_stdout(run_build_plan(app, prebuilt_plan, prebuilt_client));
                assert(std::system(prebuilt_client.c_str()) == 0);

                // Keep the interface and client unchanged while replacing only the facade object.
                std::ofstream(prebuilt_plan, std::ios::app) << "cache matrix_cache\n";
                auto cached_client = smoke_temp_root / "matrix_cached";
                assert_success_with_empty_stdout(run_build_plan(app, prebuilt_plan, cached_client));
                assert(std::system(cached_client.c_str()) == 0);
                auto cache = smoke_temp_root / "matrix_cache";
                auto cached_files = std::vector<std::pair<std::filesystem::path, std::filesystem::file_time_type>> {};
                for (auto const& file : std::filesystem::directory_iterator(cache)) {
                    // Backdate files so even a quick rewrite is visible on coarse filesystems.
                    std::filesystem::last_write_time(file.path(), file.last_write_time() - std::chrono::hours(1));
                    cached_files.emplace_back(file.path(), std::filesystem::last_write_time(file.path()));
                    if (file.path().extension() == ".osr") {
                        auto saved = std::ifstream(file.path());
                        assert(std::string(std::istreambuf_iterator<char>(saved), std::istreambuf_iterator<char>()) ==
                            client_contents);
                    }
                }
                assert(cached_files.size() == 4);

                assert_success_with_empty_stdout(app.run(unspecialized_args));
                auto retry = smoke_temp_root / "matrix_retry";
                auto stale = run_build_plan(app, prebuilt_plan, retry);
                assert(stale.exit_code == 1 && stale.stdout_text.empty());
                assert(stale.stderr_text == missing.stderr_text);
                assert(!std::filesystem::exists(retry));

                assert_success_with_empty_stdout(app.run(object_args));
                assert_success_with_empty_stdout(run_build_plan(app, prebuilt_plan, retry));
                assert(std::system(retry.c_str()) == 0);
                assert(std::distance(std::filesystem::directory_iterator(cache),
                    std::filesystem::directory_iterator {}) == 4);
                for (auto const& [path, timestamp] : cached_files) {
                    assert(std::filesystem::last_write_time(path) == timestamp);
                }
                continue;
            }

            auto result = run_build_plan(app, prebuilt_plan, prebuilt_client);
            auto source_plan = smoke_temp_root / "matrix_moved_source.obp";
            {
                auto plan = std::ofstream(source_plan);
                plan << "orison-build-plan 1\n"
                     << "entry " << package << "\n"
                     << "module tests.matrix_provider " << provider.string() << "\n"
                     << "module tests.matrix_facade " << facade.string() << "\n"
                     << "module " << package << " " << entry.string() << "\n";
            }
            auto source_error = run_build_plan(app, source_plan, smoke_temp_root / "matrix_invalid");
            assert(source_error.exit_code == 1 && result.exit_code == 1);
            assert(source_error.stderr_text.find(":14: error: use after move: source") != std::string::npos);
            assert(result.stderr_text == source_error.stderr_text);
        }
    }
    auto maybe_unit_producer_path = fixtures / "maybe_unit_interface_producer.or";
    auto maybe_unit_interface_path = smoke_temp_root / "maybe_unit_interface_producer.opi";
    auto maybe_unit_interface_result =
        run_emit_package_interface(app, maybe_unit_producer_path, maybe_unit_interface_path);
    assert_success_with_empty_stdout(maybe_unit_interface_result);
    {
        auto input = std::ifstream(maybe_unit_interface_path);
        auto contents = std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );
        assert(
            contents.find("constant ABSENT Maybe<Unit> Maybe<Unit> Empty\n") !=
            std::string::npos
        );
        assert(
            contents.find("constant PRESENT Maybe<Unit> Maybe<Unit> Some(unit)\n") !=
            std::string::npos
        );
        assert(
            contents.find("function produced_absent 0 0 Maybe<Unit> sync safe 0\n") !=
            std::string::npos
        );
        assert(
            contents.find("function produced_present 0 0 Maybe<Unit> sync safe 0\n") !=
            std::string::npos
        );
    }

    auto maybe_unit_producer_object_path = smoke_temp_root / "maybe_unit_interface_producer.o";
    auto maybe_unit_producer_object_result =
        run_emit_object(app, maybe_unit_producer_path, maybe_unit_producer_object_path);
    assert_success_with_empty_stdout(maybe_unit_producer_object_result);

    auto maybe_unit_consumer_path = fixtures / "maybe_unit_interface_consumer.or";
    auto maybe_unit_interface_path_text = maybe_unit_interface_path.string();
    auto maybe_unit_consumer_path_text = maybe_unit_consumer_path.string();
    std::array<char const*, 5> maybe_unit_consumer_ir_argv {
        "orisonc",
        "--package-interface",
        maybe_unit_interface_path_text.c_str(),
        "--emit-llvm",
        maybe_unit_consumer_path_text.c_str(),
    };
    auto maybe_unit_consumer_ir_result = app.run(
        std::span<char const* const>(
            maybe_unit_consumer_ir_argv.data(),
            maybe_unit_consumer_ir_argv.size()
        )
    );
    assert(maybe_unit_consumer_ir_result.exit_code == 0);
    assert(maybe_unit_consumer_ir_result.stderr_text.empty());
    assert(
        maybe_unit_consumer_ir_result.stdout_text.find(
            "declare i1 @__orison_fn.fixtures.maybe_unit_interface.produced_present()"
        ) !=
        std::string::npos
    );
    assert(
        maybe_unit_consumer_ir_result.stdout_text.find(
            "declare i1 @__orison_fn.fixtures.maybe_unit_interface.produced_absent()"
        ) !=
        std::string::npos
    );
    assert(maybe_unit_consumer_ir_result.stdout_text.find("@ImportedPresent") == std::string::npos);
    assert(maybe_unit_consumer_ir_result.stdout_text.find("@ImportedAbsent") == std::string::npos);

    auto maybe_unit_consumer_object_path = smoke_temp_root / "maybe_unit_interface_consumer.o";
    auto maybe_unit_consumer_object_path_text = maybe_unit_consumer_object_path.string();
    std::array<char const*, 7> maybe_unit_consumer_object_argv {
        "orisonc",
        "--package-interface",
        maybe_unit_interface_path_text.c_str(),
        "--emit-object",
        maybe_unit_consumer_path_text.c_str(),
        "-o",
        maybe_unit_consumer_object_path_text.c_str(),
    };
    auto maybe_unit_consumer_object_result = app.run(
        std::span<char const* const>(
            maybe_unit_consumer_object_argv.data(),
            maybe_unit_consumer_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(maybe_unit_consumer_object_result);

    auto maybe_unit_producer_object_input = std::ifstream(
        maybe_unit_producer_object_path,
        std::ios::in | std::ios::binary
    );
    auto maybe_unit_producer_object = std::string(
        std::istreambuf_iterator<char>(maybe_unit_producer_object_input),
        std::istreambuf_iterator<char>()
    );
    auto maybe_unit_consumer_object_input = std::ifstream(
        maybe_unit_consumer_object_path,
        std::ios::in | std::ios::binary
    );
    auto maybe_unit_consumer_object = std::string(
        std::istreambuf_iterator<char>(maybe_unit_consumer_object_input),
        std::istreambuf_iterator<char>()
    );
    auto maybe_unit_objects = std::array<std::string_view, 2> {
        maybe_unit_producer_object,
        maybe_unit_consumer_object,
    };
    auto maybe_unit_executable_path = smoke_temp_root / "maybe_unit_interface_consumer";
    auto maybe_unit_link = orison::link::HostLinker {}.link(
        maybe_unit_objects,
        maybe_unit_executable_path
    );
    assert(!maybe_unit_link.has_errors());
    assert(std::system(maybe_unit_executable_path.string().c_str()) == 0);

    auto maybe_unit_generic_producer_path = fixtures / "maybe_unit_generic_producer.or";
    auto maybe_unit_generic_interface_path = smoke_temp_root / "maybe_unit_generic_producer.opi";
    auto maybe_unit_generic_interface_result = run_emit_package_interface(
        app,
        maybe_unit_generic_producer_path,
        maybe_unit_generic_interface_path
    );
    assert_success_with_empty_stdout(maybe_unit_generic_interface_result);

    auto maybe_unit_generic_consumer_path = fixtures / "maybe_unit_generic_consumer.or";
    auto maybe_unit_generic_requests_path = smoke_temp_root / "maybe_unit_generic_consumer.osr";
    auto maybe_unit_generic_requests_result = run_emit_specialization_requests(
        app,
        maybe_unit_generic_interface_path,
        maybe_unit_generic_consumer_path,
        maybe_unit_generic_requests_path
    );
    assert_success_with_empty_stdout(maybe_unit_generic_requests_result);
    {
        auto input = std::ifstream(maybe_unit_generic_requests_path);
        auto contents = std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );
        assert(
            contents ==
            "orison-specialization-requests 1\n"
            "request fixtures.maybe_unit_generic choose 1 Completion "
                "fixtures.maybe_unit_generic::Completion\n"
        );
    }

    auto maybe_unit_generic_requests_path_text = maybe_unit_generic_requests_path.string();
    auto maybe_unit_generic_producer_path_text = maybe_unit_generic_producer_path.string();
    std::array<char const*, 5> maybe_unit_generic_producer_ir_argv {
        "orisonc",
        "--specialization-requests",
        maybe_unit_generic_requests_path_text.c_str(),
        "--emit-llvm",
        maybe_unit_generic_producer_path_text.c_str(),
    };
    auto maybe_unit_generic_producer_ir_result = app.run(
        std::span<char const* const>(
            maybe_unit_generic_producer_ir_argv.data(),
            maybe_unit_generic_producer_ir_argv.size()
        )
    );
    assert(maybe_unit_generic_producer_ir_result.exit_code == 0);
    assert(maybe_unit_generic_producer_ir_result.stderr_text.empty());
    assert(
        maybe_unit_generic_producer_ir_result.stdout_text.find(
            "define i1 @__orison_fn.fixtures.maybe_unit_generic.choose__Completion(i1 %left, i1 %right)"
        ) != std::string::npos
    );

    auto maybe_unit_generic_interface_path_text = maybe_unit_generic_interface_path.string();
    auto maybe_unit_generic_consumer_path_text = maybe_unit_generic_consumer_path.string();
    std::array<char const*, 5> maybe_unit_generic_consumer_ir_argv {
        "orisonc",
        "--package-interface",
        maybe_unit_generic_interface_path_text.c_str(),
        "--emit-llvm",
        maybe_unit_generic_consumer_path_text.c_str(),
    };
    auto maybe_unit_generic_consumer_ir_result = app.run(
        std::span<char const* const>(
            maybe_unit_generic_consumer_ir_argv.data(),
            maybe_unit_generic_consumer_ir_argv.size()
        )
    );
    assert(maybe_unit_generic_consumer_ir_result.exit_code == 0);
    assert(maybe_unit_generic_consumer_ir_result.stderr_text.empty());
    assert(
        maybe_unit_generic_consumer_ir_result.stdout_text.find(
            "declare i1 @__orison_fn.fixtures.maybe_unit_generic.choose__Completion(i1, i1)"
        ) != std::string::npos
    );

    auto maybe_unit_generic_producer_object_path = smoke_temp_root / "maybe_unit_generic_producer.o";
    auto maybe_unit_generic_producer_object_path_text = maybe_unit_generic_producer_object_path.string();
    std::array<char const*, 7> maybe_unit_generic_producer_object_argv {
        "orisonc",
        "--specialization-requests",
        maybe_unit_generic_requests_path_text.c_str(),
        "--emit-object",
        maybe_unit_generic_producer_path_text.c_str(),
        "-o",
        maybe_unit_generic_producer_object_path_text.c_str(),
    };
    auto maybe_unit_generic_producer_object_result = app.run(
        std::span<char const* const>(
            maybe_unit_generic_producer_object_argv.data(),
            maybe_unit_generic_producer_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(maybe_unit_generic_producer_object_result);

    auto maybe_unit_generic_consumer_object_path = smoke_temp_root / "maybe_unit_generic_consumer.o";
    auto maybe_unit_generic_consumer_object_path_text = maybe_unit_generic_consumer_object_path.string();
    std::array<char const*, 7> maybe_unit_generic_consumer_object_argv {
        "orisonc",
        "--package-interface",
        maybe_unit_generic_interface_path_text.c_str(),
        "--emit-object",
        maybe_unit_generic_consumer_path_text.c_str(),
        "-o",
        maybe_unit_generic_consumer_object_path_text.c_str(),
    };
    auto maybe_unit_generic_consumer_object_result = app.run(
        std::span<char const* const>(
            maybe_unit_generic_consumer_object_argv.data(),
            maybe_unit_generic_consumer_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(maybe_unit_generic_consumer_object_result);

    auto maybe_unit_generic_producer_object_input = std::ifstream(
        maybe_unit_generic_producer_object_path,
        std::ios::in | std::ios::binary
    );
    auto maybe_unit_generic_producer_object = std::string(
        std::istreambuf_iterator<char>(maybe_unit_generic_producer_object_input),
        std::istreambuf_iterator<char>()
    );
    auto maybe_unit_generic_consumer_object_input = std::ifstream(
        maybe_unit_generic_consumer_object_path,
        std::ios::in | std::ios::binary
    );
    auto maybe_unit_generic_consumer_object = std::string(
        std::istreambuf_iterator<char>(maybe_unit_generic_consumer_object_input),
        std::istreambuf_iterator<char>()
    );
    auto maybe_unit_generic_objects = std::array<std::string_view, 2> {
        maybe_unit_generic_producer_object,
        maybe_unit_generic_consumer_object,
    };
    auto maybe_unit_generic_executable_path = smoke_temp_root / "maybe_unit_generic_consumer";
    auto maybe_unit_generic_link = orison::link::HostLinker {}.link(
        maybe_unit_generic_objects,
        maybe_unit_generic_executable_path
    );
    assert(!maybe_unit_generic_link.has_errors());
    assert(std::system(maybe_unit_generic_executable_path.string().c_str()) == 0);

    auto maybe_unit_generic_plan_path = smoke_temp_root / "maybe_unit_generic.obp";
    {
        auto output = std::ofstream(maybe_unit_generic_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry fixtures.maybe_unit_generic_consumer\n";
        output << "module fixtures.maybe_unit_generic "
               << maybe_unit_generic_producer_path.string() << "\n";
        output << "module fixtures.maybe_unit_generic_consumer "
               << maybe_unit_generic_consumer_path.string() << "\n";
    }
    auto maybe_unit_generic_plan_executable_path =
        smoke_temp_root / "maybe_unit_generic_plan_consumer";
    auto maybe_unit_generic_plan_result = run_build_plan(
        app,
        maybe_unit_generic_plan_path,
        maybe_unit_generic_plan_executable_path
    );
    assert_success_with_empty_stdout(maybe_unit_generic_plan_result);
    assert(std::system(maybe_unit_generic_plan_executable_path.string().c_str()) == 0);

    auto owned_choice_producer_path = smoke_temp_root / "owned choice producer.or";
    write_fixture(
        owned_choice_producer_path,
        "external.ownedchoice",
        {
            "public record Payload",
            "    public value: UInt32",
            "public choice BufferChoice",
            "    Ready(values: DynamicArray<Payload>)",
            "    Empty",
            "public function make_buffer(value: UInt32) -> BufferChoice",
            "    var values: DynamicArray<Payload> = DynamicArray()",
            "    values.push(Payload(value))",
            "    Ready(values)",
        }
    );
    auto owned_choice_interface_path = smoke_temp_root / "owned_choice_producer.opi";
    auto owned_choice_interface_result = run_emit_package_interface(
        app,
        owned_choice_producer_path,
        owned_choice_interface_path
    );
    assert_success_with_empty_stdout(owned_choice_interface_result);
    {
        auto input = std::ifstream(owned_choice_interface_path);
        auto contents = std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );
        assert(
            contents.find(
                "cleanup Payload __orison_owned_cleanup.Payload.external.ownedchoice\n"
            ) != std::string::npos
        );
    }
    auto owned_choice_consumer_path = smoke_temp_root / "owned choice consumer.or";
    write_fixture(
        owned_choice_consumer_path,
        "demo.ownedchoiceconsumer",
        {
            "import",
            "    Payload from external.ownedchoice",
            "    BufferChoice as ExternalBufferChoice from external.ownedchoice",
            "    make_buffer from external.ownedchoice",
            "function main() -> UInt32",
            "    let result: ExternalBufferChoice = make_buffer(42 as UInt32)",
            "    0 as UInt32",
        }
    );
    auto owned_choice_plan_path = smoke_temp_root / "owned_choice.obp";
    {
        auto output = std::ofstream(owned_choice_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry demo.ownedchoiceconsumer\n";
        output << "module external.ownedchoice owned choice producer.or\n";
        output << "module demo.ownedchoiceconsumer owned choice consumer.or\n";
    }
    auto owned_choice_plan_executable_path = smoke_temp_root / "owned_choice_consumer";
    auto owned_choice_plan_result = run_build_plan(
        app,
        owned_choice_plan_path,
        owned_choice_plan_executable_path
    );
    assert_success_with_empty_stdout(owned_choice_plan_result);
    assert(std::system(owned_choice_plan_executable_path.string().c_str()) == 0);

    auto transitive_cleanup_producer_path = smoke_temp_root / "transitive_cleanup_producer.or";
    write_fixture(
        transitive_cleanup_producer_path,
        "external.cleanupsource",
        {
            "public record Payload",
            "    public values: DynamicArray<UInt32>",
            "public function make_payload(value: UInt32) -> Payload",
            "    var values: DynamicArray<UInt32> = DynamicArray()",
            "    values.push(value)",
            "    Payload(values)",
            "public function exercise_payload_cleanup(value: UInt32) -> UInt32",
            "    let payload: Payload = make_payload(value)",
            "    0 as UInt32",
        }
    );
    auto transitive_cleanup_facade_path = smoke_temp_root / "transitive_cleanup_facade.or";
    write_fixture(
        transitive_cleanup_facade_path,
        "external.cleanupfacade",
        {
            "import",
            "    Payload from external.cleanupsource",
            "    make_payload from external.cleanupsource",
            "public record Envelope",
            "    public payload: Payload",
            "public function make_envelope(value: UInt32) -> Envelope",
            "    Envelope(make_payload(value))",
            "public function exercise_envelope_cleanup(value: UInt32) -> UInt32",
            "    let envelope: Envelope = make_envelope(value)",
            "    0 as UInt32",
        }
    );
    auto transitive_cleanup_consumer_path = smoke_temp_root / "transitive_cleanup_consumer.or";
    write_fixture(
        transitive_cleanup_consumer_path,
        "demo.transitivecleanup",
        {
            "import",
            "    Envelope from external.cleanupfacade",
            "    make_envelope from external.cleanupfacade",
            "function main() -> UInt32",
            "    let envelope: Envelope = make_envelope(42 as UInt32)",
            "    0 as UInt32",
        }
    );
    auto transitive_cleanup_plan_path = smoke_temp_root / "transitive_cleanup.obp";
    {
        auto output = std::ofstream(transitive_cleanup_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry demo.transitivecleanup\n";
        output << "module external.cleanupsource transitive_cleanup_producer.or\n";
        output << "module external.cleanupfacade transitive_cleanup_facade.or\n";
        output << "module demo.transitivecleanup transitive_cleanup_consumer.or\n";
    }
    auto transitive_cleanup_plan_executable_path =
        smoke_temp_root / "transitive_cleanup_consumer";
    auto transitive_cleanup_plan_result = run_build_plan(
        app,
        transitive_cleanup_plan_path,
        transitive_cleanup_plan_executable_path
    );
    assert_success_with_empty_stdout(transitive_cleanup_plan_result);
    assert(std::system(transitive_cleanup_plan_executable_path.string().c_str()) == 0);

    auto concrete_alias_cleanup_producer_path = fixtures / "transitive_cleanup_producer.or";
    auto concrete_alias_cleanup_producer_interface_path =
        smoke_temp_root / "concrete_alias_cleanup_producer.opi";
    auto concrete_alias_cleanup_producer_interface_result = run_emit_package_interface(
        app,
        concrete_alias_cleanup_producer_path,
        concrete_alias_cleanup_producer_interface_path
    );
    assert_success_with_empty_stdout(concrete_alias_cleanup_producer_interface_result);
    auto concrete_alias_cleanup_producer_object_path =
        smoke_temp_root / "concrete_alias_cleanup_producer.o";
    auto concrete_alias_cleanup_producer_object_result = run_emit_object(
        app,
        concrete_alias_cleanup_producer_path,
        concrete_alias_cleanup_producer_object_path
    );
    assert_success_with_empty_stdout(concrete_alias_cleanup_producer_object_result);

    auto concrete_alias_cleanup_facade_path = fixtures / "concrete_alias_cleanup_facade.or";
    auto concrete_alias_cleanup_facade_interface_path =
        smoke_temp_root / "concrete_alias_cleanup_facade.opi";
    auto concrete_alias_cleanup_producer_interface_path_text =
        concrete_alias_cleanup_producer_interface_path.string();
    auto concrete_alias_cleanup_facade_path_text = concrete_alias_cleanup_facade_path.string();
    auto concrete_alias_cleanup_facade_interface_path_text =
        concrete_alias_cleanup_facade_interface_path.string();
    std::array<char const*, 7> concrete_alias_cleanup_facade_interface_argv {
        "orisonc",
        "--package-interface",
        concrete_alias_cleanup_producer_interface_path_text.c_str(),
        "--emit-package-interface",
        concrete_alias_cleanup_facade_path_text.c_str(),
        "-o",
        concrete_alias_cleanup_facade_interface_path_text.c_str(),
    };
    auto concrete_alias_cleanup_facade_interface_result = app.run(
        std::span<char const* const>(
            concrete_alias_cleanup_facade_interface_argv.data(),
            concrete_alias_cleanup_facade_interface_argv.size()
        )
    );
    assert_success_with_empty_stdout(concrete_alias_cleanup_facade_interface_result);
    {
        auto input = std::ifstream(concrete_alias_cleanup_facade_interface_path);
        auto contents = std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );
        assert(contents.find("type alias PayloadEnvelope 0\n") != std::string::npos);
        assert(contents.find("alias PayloadEnvelope Envelope<Payload> ") != std::string::npos);
        assert(contents.find("type alias StoredPayloadEnvelope 0\n") != std::string::npos);
        assert(contents.find("alias StoredPayloadEnvelope PayloadEnvelope ") != std::string::npos);
    }

    auto concrete_alias_cleanup_facade_object_path =
        smoke_temp_root / "concrete_alias_cleanup_facade.o";
    auto concrete_alias_cleanup_facade_object_path_text =
        concrete_alias_cleanup_facade_object_path.string();
    std::array<char const*, 7> concrete_alias_cleanup_facade_object_argv {
        "orisonc",
        "--package-interface",
        concrete_alias_cleanup_producer_interface_path_text.c_str(),
        "--emit-object",
        concrete_alias_cleanup_facade_path_text.c_str(),
        "-o",
        concrete_alias_cleanup_facade_object_path_text.c_str(),
    };
    auto concrete_alias_cleanup_facade_object_result = app.run(
        std::span<char const* const>(
            concrete_alias_cleanup_facade_object_argv.data(),
            concrete_alias_cleanup_facade_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(concrete_alias_cleanup_facade_object_result);

    auto concrete_alias_cleanup_consumer_path = fixtures / "concrete_alias_cleanup_consumer.or";
    auto concrete_alias_cleanup_prebuilt_plan_path =
        smoke_temp_root / "concrete_alias_cleanup_prebuilt.obp";
    {
        auto output = std::ofstream(concrete_alias_cleanup_prebuilt_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry tests.concretealiascleanup\n";
        output << "interface external.cleanupsource concrete_alias_cleanup_producer.opi\n";
        output << "object external.cleanupsource concrete_alias_cleanup_producer.o\n";
        output << "interface external.concretealiascleanup concrete_alias_cleanup_facade.opi\n";
        output << "object external.concretealiascleanup concrete_alias_cleanup_facade.o\n";
        output << "depends external.concretealiascleanup external.cleanupsource\n";
        output << "module tests.concretealiascleanup "
               << concrete_alias_cleanup_consumer_path.string() << "\n";
    }
    auto concrete_alias_cleanup_prebuilt_executable_path =
        smoke_temp_root / "concrete_alias_cleanup_prebuilt_consumer";
    auto concrete_alias_cleanup_prebuilt_plan_result = run_build_plan(
        app,
        concrete_alias_cleanup_prebuilt_plan_path,
        concrete_alias_cleanup_prebuilt_executable_path
    );
    assert_success_with_empty_stdout(concrete_alias_cleanup_prebuilt_plan_result);
    assert(std::system(concrete_alias_cleanup_prebuilt_executable_path.string().c_str()) == 0);

    auto concrete_alias_choice_cleanup_facade_path =
        fixtures / "concrete_alias_choice_cleanup_facade.or";
    auto concrete_alias_choice_cleanup_facade_interface_path =
        smoke_temp_root / "concrete_alias_choice_cleanup_facade.opi";
    auto concrete_alias_choice_cleanup_facade_path_text =
        concrete_alias_choice_cleanup_facade_path.string();
    auto concrete_alias_choice_cleanup_facade_interface_path_text =
        concrete_alias_choice_cleanup_facade_interface_path.string();
    std::array<char const*, 7> concrete_alias_choice_cleanup_facade_interface_argv {
        "orisonc",
        "--package-interface",
        concrete_alias_cleanup_producer_interface_path_text.c_str(),
        "--emit-package-interface",
        concrete_alias_choice_cleanup_facade_path_text.c_str(),
        "-o",
        concrete_alias_choice_cleanup_facade_interface_path_text.c_str(),
    };
    auto concrete_alias_choice_cleanup_facade_interface_result = app.run(
        std::span<char const* const>(
            concrete_alias_choice_cleanup_facade_interface_argv.data(),
            concrete_alias_choice_cleanup_facade_interface_argv.size()
        )
    );
    assert_success_with_empty_stdout(concrete_alias_choice_cleanup_facade_interface_result);
    {
        auto input = std::ifstream(concrete_alias_choice_cleanup_facade_interface_path);
        auto contents = std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );
        assert(contents.find("type choice Selection 1 Value\n") != std::string::npos);
        assert(contents.find("variant Selection Present 1 value Value Value\n") != std::string::npos);
        assert(contents.find("variant Selection Empty 0\n") != std::string::npos);
        assert(contents.find("type alias PayloadSelection 0\n") != std::string::npos);
        assert(contents.find("alias PayloadSelection Selection<Payload> ") != std::string::npos);
        assert(contents.find("type alias StoredPayloadSelection 0\n") != std::string::npos);
        assert(contents.find("alias StoredPayloadSelection PayloadSelection ") != std::string::npos);
    }

    auto concrete_alias_choice_cleanup_facade_object_path =
        smoke_temp_root / "concrete_alias_choice_cleanup_facade.o";
    auto concrete_alias_choice_cleanup_facade_object_path_text =
        concrete_alias_choice_cleanup_facade_object_path.string();
    std::array<char const*, 7> concrete_alias_choice_cleanup_facade_object_argv {
        "orisonc",
        "--package-interface",
        concrete_alias_cleanup_producer_interface_path_text.c_str(),
        "--emit-object",
        concrete_alias_choice_cleanup_facade_path_text.c_str(),
        "-o",
        concrete_alias_choice_cleanup_facade_object_path_text.c_str(),
    };
    auto concrete_alias_choice_cleanup_facade_object_result = app.run(
        std::span<char const* const>(
            concrete_alias_choice_cleanup_facade_object_argv.data(),
            concrete_alias_choice_cleanup_facade_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(concrete_alias_choice_cleanup_facade_object_result);

    auto concrete_alias_choice_cleanup_consumer_path =
        fixtures / "concrete_alias_choice_cleanup_consumer.or";
    auto concrete_alias_choice_cleanup_prebuilt_plan_path =
        smoke_temp_root / "concrete_alias_choice_cleanup_prebuilt.obp";
    {
        auto output = std::ofstream(concrete_alias_choice_cleanup_prebuilt_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry tests.concretealiaschoicecleanup\n";
        output << "interface external.cleanupsource concrete_alias_cleanup_producer.opi\n";
        output << "object external.cleanupsource concrete_alias_cleanup_producer.o\n";
        output << "interface external.concretealiaschoicecleanup "
               << "concrete_alias_choice_cleanup_facade.opi\n";
        output << "object external.concretealiaschoicecleanup "
               << "concrete_alias_choice_cleanup_facade.o\n";
        output << "depends external.concretealiaschoicecleanup external.cleanupsource\n";
        output << "module tests.concretealiaschoicecleanup "
               << concrete_alias_choice_cleanup_consumer_path.string() << "\n";
    }
    auto concrete_alias_choice_cleanup_prebuilt_executable_path =
        smoke_temp_root / "concrete_alias_choice_cleanup_prebuilt_consumer";
    auto concrete_alias_choice_cleanup_prebuilt_plan_result = run_build_plan(
        app,
        concrete_alias_choice_cleanup_prebuilt_plan_path,
        concrete_alias_choice_cleanup_prebuilt_executable_path
    );
    assert_success_with_empty_stdout(concrete_alias_choice_cleanup_prebuilt_plan_result);
    assert(std::system(concrete_alias_choice_cleanup_prebuilt_executable_path.string().c_str()) == 0);

    auto generic_producer_path = smoke_temp_root / "generic producer.or";
    write_fixture(
        generic_producer_path,
        "external.generics",
        {
            "public function choose<Value>(left: Value, right: Value) -> Value",
            "    left",
        }
    );
    auto generic_interface_path = smoke_temp_root / "generic_producer.opi";
    auto generic_interface_result =
        run_emit_package_interface(app, generic_producer_path, generic_interface_path);
    assert_success_with_empty_stdout(generic_interface_result);

    auto generic_consumer_path = smoke_temp_root / "generic consumer.or";
    write_fixture(
        generic_consumer_path,
        "demo.genericconsumer",
        {
            "import",
            "    choose as select from external.generics",
            "function main() -> UInt32",
            "    select(40 as UInt32, 41 as UInt32) - 40 as UInt32",
        }
    );
    auto specialization_requests_path = smoke_temp_root / "generic_consumer.osr";
    {
        auto stale_requests = std::ofstream(specialization_requests_path);
        stale_requests << "stale requests\n";
    }
    auto specialization_requests_result = run_emit_specialization_requests(
        app,
        generic_interface_path,
        generic_consumer_path,
        specialization_requests_path
    );
    assert_success_with_empty_stdout(specialization_requests_result);
    {
        auto input = std::ifstream(specialization_requests_path);
        auto contents = std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        );
        assert(
            contents ==
            "orison-specialization-requests 1\n"
            "request external.generics choose 1 UInt32 UInt32\n"
        );
    }

    auto specialization_requests_path_text = specialization_requests_path.string();
    auto generic_producer_path_text = generic_producer_path.string();
    auto generic_producer_object_path = smoke_temp_root / "generic_producer.o";
    auto generic_producer_object_path_text = generic_producer_object_path.string();
    std::array<char const*, 9> generic_producer_object_argv {
        "orisonc",
        "--specialization-requests",
        specialization_requests_path_text.c_str(),
        "--specialization-requests",
        specialization_requests_path_text.c_str(),
        "--emit-object",
        generic_producer_path_text.c_str(),
        "-o",
        generic_producer_object_path_text.c_str(),
    };
    auto generic_producer_object_result = app.run(
        std::span<char const* const>(
            generic_producer_object_argv.data(),
            generic_producer_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(generic_producer_object_result);

    auto generic_interface_path_text = generic_interface_path.string();
    auto generic_consumer_path_text = generic_consumer_path.string();
    auto generic_consumer_object_path = smoke_temp_root / "generic_consumer.o";
    auto generic_consumer_object_path_text = generic_consumer_object_path.string();
    std::array<char const*, 7> generic_consumer_object_argv {
        "orisonc",
        "--package-interface",
        generic_interface_path_text.c_str(),
        "--emit-object",
        generic_consumer_path_text.c_str(),
        "-o",
        generic_consumer_object_path_text.c_str(),
    };
    auto generic_consumer_object_result = app.run(
        std::span<char const* const>(
            generic_consumer_object_argv.data(),
            generic_consumer_object_argv.size()
        )
    );
    assert_success_with_empty_stdout(generic_consumer_object_result);

    auto generic_producer_object_input = std::ifstream(
        generic_producer_object_path,
        std::ios::in | std::ios::binary
    );
    auto generic_producer_object = std::string(
        std::istreambuf_iterator<char>(generic_producer_object_input),
        std::istreambuf_iterator<char>()
    );
    auto generic_consumer_object_input = std::ifstream(
        generic_consumer_object_path,
        std::ios::in | std::ios::binary
    );
    auto generic_consumer_object = std::string(
        std::istreambuf_iterator<char>(generic_consumer_object_input),
        std::istreambuf_iterator<char>()
    );
    auto generic_object_images = std::array<std::string_view, 2> {
        generic_producer_object,
        generic_consumer_object,
    };
    auto generic_executable_path = smoke_temp_root / "generic_consumer";
    auto generic_link = orison::link::HostLinker {}.link(
        generic_object_images,
        generic_executable_path
    );
    assert(!generic_link.has_errors());
    assert(std::system(generic_executable_path.string().c_str()) == 0);

    auto unrelated_path = smoke_temp_root / "unrelated.or";
    write_fixture(
        unrelated_path,
        "demo.unrelated",
        {
            "function main() -> UInt32",
            "    99 as UInt32",
        }
    );
    auto build_plan_path = smoke_temp_root / "generic.obp";
    {
        auto output = std::ofstream(build_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry demo.genericconsumer\n";
        output << "cache build cache\n";
        output << "module demo.unrelated unrelated.or\n";
        output << "module external.generics generic producer.or\n";
        output << "module demo.genericconsumer generic consumer.or\n";
    }
    auto build_plan_executable_path = smoke_temp_root / "generic_build_plan";
    auto build_plan_result = run_build_plan(
        app,
        build_plan_path,
        build_plan_executable_path
    );
    assert_success_with_empty_stdout(build_plan_result);
    assert(std::system(build_plan_executable_path.string().c_str()) == 0);

    auto external_layout_path = smoke_temp_root / "external layout.or";
    write_fixture(
        external_layout_path,
        "external.layout",
        {
            "public record Detail",
            "    public value: UInt32",
            "public type PublicDetail = Detail",
        }
    );
    auto local_type_consumer_path = smoke_temp_root / "local type consumer.or";
    write_fixture(
        local_type_consumer_path,
        "demo.localtypeconsumer",
        {
            "import",
            "    choose as select from external.generics",
            "    PublicDetail as ExternalDetail from external.layout",
            "public choice State",
            "    Ready(detail: ExternalDetail)",
            "    Empty",
            "public record Payload",
            "    public state: State",
            "function make_payload() -> Payload",
            "    Payload(Empty)",
            "function read_payload(value: Payload) -> UInt32",
            "    switch value.state",
            "        Ready(detail) => 1 as UInt32",
            "        Empty => 40 as UInt32",
            "function main() -> UInt32",
            "    read_payload(select(make_payload(), make_payload())) - 40 as UInt32",
        }
    );
    auto local_type_build_plan_path = smoke_temp_root / "local_type_generic.obp";
    {
        auto output = std::ofstream(local_type_build_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry demo.localtypeconsumer\n";
        output << "module external.generics generic producer.or\n";
        output << "module external.layout external layout.or\n";
        output << "module demo.localtypeconsumer local type consumer.or\n";
    }
    auto local_type_executable_path = smoke_temp_root / "local_type_generic_build_plan";
    auto local_type_build_plan_result = run_build_plan(
        app,
        local_type_build_plan_path,
        local_type_executable_path
    );
    assert_success_with_empty_stdout(local_type_build_plan_result);
    assert(std::system(local_type_executable_path.string().c_str()) == 0);

    auto concrete_alias_cleanup_generic_consumer_path =
        fixtures / "concrete_alias_cleanup_generic_consumer.or";
    auto concrete_alias_cleanup_generic_plan_path =
        smoke_temp_root / "concrete_alias_cleanup_generic.obp";
    {
        auto output = std::ofstream(concrete_alias_cleanup_generic_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry tests.concretealiascleanupgeneric\n";
        output << "module external.generics generic producer.or\n";
        output << "interface external.cleanupsource concrete_alias_cleanup_producer.opi\n";
        output << "object external.cleanupsource concrete_alias_cleanup_producer.o\n";
        output << "interface external.concretealiascleanup concrete_alias_cleanup_facade.opi\n";
        output << "object external.concretealiascleanup concrete_alias_cleanup_facade.o\n";
        output << "depends external.concretealiascleanup external.cleanupsource\n";
        output << "module tests.concretealiascleanupgeneric "
               << concrete_alias_cleanup_generic_consumer_path.string() << "\n";
    }
    auto concrete_alias_cleanup_generic_executable_path =
        smoke_temp_root / "concrete_alias_cleanup_generic_consumer";
    auto concrete_alias_cleanup_generic_plan_result = run_build_plan(
        app,
        concrete_alias_cleanup_generic_plan_path,
        concrete_alias_cleanup_generic_executable_path
    );
    assert_success_with_empty_stdout(concrete_alias_cleanup_generic_plan_result);
    assert(std::system(concrete_alias_cleanup_generic_executable_path.string().c_str()) == 0);

    auto concrete_alias_choice_cleanup_generic_consumer_path =
        fixtures / "concrete_alias_choice_cleanup_generic_consumer.or";
    auto concrete_alias_choice_cleanup_generic_plan_path =
        smoke_temp_root / "concrete_alias_choice_cleanup_generic.obp";
    {
        auto output = std::ofstream(concrete_alias_choice_cleanup_generic_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry tests.concretealiaschoicecleanupgeneric\n";
        output << "module external.generics generic producer.or\n";
        output << "interface external.cleanupsource concrete_alias_cleanup_producer.opi\n";
        output << "object external.cleanupsource concrete_alias_cleanup_producer.o\n";
        output << "interface external.concretealiaschoicecleanup "
               << "concrete_alias_choice_cleanup_facade.opi\n";
        output << "object external.concretealiaschoicecleanup "
               << "concrete_alias_choice_cleanup_facade.o\n";
        output << "depends external.concretealiaschoicecleanup external.cleanupsource\n";
        output << "module tests.concretealiaschoicecleanupgeneric "
               << concrete_alias_choice_cleanup_generic_consumer_path.string() << "\n";
    }
    auto concrete_alias_choice_cleanup_generic_executable_path =
        smoke_temp_root / "concrete_alias_choice_cleanup_generic_consumer";
    auto concrete_alias_choice_cleanup_generic_plan_result = run_build_plan(
        app,
        concrete_alias_choice_cleanup_generic_plan_path,
        concrete_alias_choice_cleanup_generic_executable_path
    );
    assert_success_with_empty_stdout(concrete_alias_choice_cleanup_generic_plan_result);
    assert(std::system(concrete_alias_choice_cleanup_generic_executable_path.string().c_str()) == 0);

    auto alias_abi_producer_path = smoke_temp_root / "alias abi producer.or";
    write_fixture(
        alias_abi_producer_path,
        "external.aliasabi",
        {
            "public record Detail",
            "    public value: UInt32",
            "public type DetailAlias = Detail",
            "public type PublicDetail = DetailAlias",
            "public choice Status",
            "    Ready(value: UInt32)",
            "    Empty",
            "public type StatusAlias = Status",
            "public type PublicStatus = StatusAlias",
            "public type CountAlias = UInt32",
            "public type PublicCount = CountAlias",
            "public type PublicSigned = Int32",
            "public type PublicFlag = Bool",
            "public type PublicAddress = Address",
            "public type PublicWordPointer = Pointer<UInt32>",
            "public type PublicOffset = UInt64",
            "public choice Maybe<T>",
            "    Some(value: T)",
            "    Empty",
            "public type PublicMaybeCount = Maybe<UInt32>",
            "public type PublicMaybeDetail = Maybe<Detail>",
            "public type PublicCounts = Array<UInt32, 2>",
            "public function make_detail(value: UInt32) -> PublicDetail",
            "    Detail(value) as PublicDetail",
            "public function read_detail(value: PublicDetail) -> UInt32",
            "    value.value",
            "public function make_status(value: UInt32) -> PublicStatus",
            "    Ready(value) as PublicStatus",
            "public function read_status(value: PublicStatus) -> UInt32",
            "    switch value",
            "        Ready(payload) => payload",
            "        Empty => 0 as UInt32",
            "public function pass_count(value: PublicCount) -> PublicCount",
            "    value",
            "public function make_maybe_count(value: UInt32) -> PublicMaybeCount",
            "    Some(value) as PublicMaybeCount",
            "public function make_maybe_detail(value: UInt32) -> PublicMaybeDetail",
            "    let concrete: Maybe<Detail> = Some(Detail(value))",
            "    concrete as PublicMaybeDetail",
            "public function read_maybe_count(value: PublicMaybeCount) -> UInt32",
            "    switch value",
            "        Some(payload) => payload",
            "        Empty => 0 as UInt32",
            "public function pass_counts(value: PublicCounts) -> PublicCounts",
            "    value",
        }
    );
    auto alias_abi_consumer_path = smoke_temp_root / "alias abi consumer.or";
    write_fixture(
        alias_abi_consumer_path,
        "demo.aliasabiconsumer",
        {
            "import",
            "    Detail as ExternalDetailRecord from external.aliasabi",
            "    PublicDetail as ExternalDetail from external.aliasabi",
            "    PublicCount as ExternalCount from external.aliasabi",
            "    PublicSigned as ExternalSigned from external.aliasabi",
            "    PublicFlag as ExternalFlag from external.aliasabi",
            "    PublicAddress as ExternalAddress from external.aliasabi",
            "    PublicWordPointer as ExternalWordPointer from external.aliasabi",
            "    PublicOffset as ExternalOffset from external.aliasabi",
            "    PublicCounts as ExternalCounts from external.aliasabi",
            "    PublicMaybeCount as ExternalMaybeCount from external.aliasabi",
            "    PublicMaybeDetail as ExternalMaybeDetail from external.aliasabi",
            "    PublicStatus as ExternalStatus from external.aliasabi",
            "    make_detail from external.aliasabi",
            "    make_maybe_count from external.aliasabi",
            "    make_maybe_detail from external.aliasabi",
            "    make_status from external.aliasabi",
            "    pass_count from external.aliasabi",
            "    pass_counts from external.aliasabi",
            "    read_detail from external.aliasabi",
            "    read_maybe_count from external.aliasabi",
            "    read_status from external.aliasabi",
            "function round_trip(value: ExternalDetail) -> UInt32",
            "    value.value",
            "function make_external_maybe_count(value: UInt32) -> ExternalMaybeCount",
            "    Some(value)",
            "function read_external_status(value: ExternalStatus) -> UInt32",
            "    read_status(value)",
            "function read_external_counts(value: ExternalCounts) -> UInt32",
            "    value[0] + value[1]",
            "extend UInt32",
            "    function increment(this: shared This) -> UInt32",
            "        this + 1 as UInt32",
            "function read_external_method(value: ExternalCount) -> UInt32",
            "    value.increment()",
            "type LocalCount = ExternalCount",
            "type LocalSigned = ExternalSigned",
            "type LocalFlag = ExternalFlag",
            "type LocalAddress = ExternalAddress",
            "type LocalWordPointer = ExternalWordPointer",
            "type LocalOffset = ExternalOffset",
            "record AliasCell",
            "    public value: UInt32",
            "function arithmetic_aliases(value: LocalCount) -> LocalCount",
            "    let added = value + (5 as LocalCount)",
            "    let subtracted = added - (2 as LocalCount)",
            "    let multiplied = subtracted * (3 as LocalCount)",
            "    let divided = multiplied / (4 as LocalCount)",
            "    divided % (7 as LocalCount)",
            "function bitwise_aliases(value: LocalCount) -> LocalCount",
            "    let inverted = bit_not value",
            "    let masked = inverted bit_and (255 as LocalCount)",
            "    let combined = masked bit_or (2 as LocalCount)",
            "    let toggled = combined bit_xor (7 as LocalCount)",
            "    let moved = toggled shift_left (1 as LocalCount)",
            "    moved shift_right (2 as LocalCount)",
            "function signed_alias(value: LocalSigned) -> LocalSigned",
            "    -value",
            "function comparison_alias(value: ExternalCount) -> Bool",
            "    value >= (2 as ExternalCount) and value != (3 as ExternalCount)",
            "function boolean_alias(value: LocalFlag) -> Bool",
            "    not value or (value and (true as LocalFlag))",
            "function if_alias(flag: LocalFlag) -> UInt32",
            "    if flag",
            "        return 1 as UInt32",
            "    0 as UInt32",
            "function guard_alias(flag: LocalFlag) -> UInt32",
            "    guard flag else",
            "        return 0 as UInt32",
            "    1 as UInt32",
            "function while_alias(flag: LocalFlag) -> UInt32",
            "    var running = flag",
            "    var result = 0 as UInt32",
            "    while running",
            "        result = 1 as UInt32",
            "        running = false as LocalFlag",
            "    result",
            "function repeat_alias(flag: LocalFlag) -> UInt32",
            "    var count = 0 as UInt32",
            "    repeat",
            "        count = count + 1 as UInt32",
            "    while flag",
            "    count",
            "function bool_switch_alias(flag: LocalFlag) -> UInt32",
            "    switch flag",
            "        true => 1 as UInt32",
            "        false => 0 as UInt32",
            "function integer_switch_alias(value: LocalCount) -> UInt32",
            "    switch value",
            "        2 as LocalCount => 1 as UInt32",
            "        default => 0 as UInt32",
            "unsafe function low_level_aliases() -> UInt32",
            "    var cell = AliasCell(1 as UInt32)",
            "    let address: LocalAddress = address_of(cell.value) as LocalAddress",
            "    let pointer: LocalWordPointer = Pointer(address)",
            "    raw_write(pointer, 7 as LocalCount)",
            "    let next: LocalWordPointer = raw_offset(pointer, 0 as LocalOffset)",
            "    volatile_write(next, 9 as LocalCount)",
            "    let loaded: LocalCount = volatile_read(next) as LocalCount",
            "    (loaded + (raw_read(pointer) as LocalCount)) as UInt32",
            "unsafe function main() -> UInt32",
            "    round_trip(make_detail(42 as UInt32)) + "
            "read_external_status(make_status(7 as UInt32)) + "
            "(pass_count(5 as ExternalCount) as UInt32) + "
            "read_maybe_count(make_external_maybe_count(8 as UInt32)) + "
            "read_maybe_count(make_maybe_detail(9 as UInt32)?.value as ExternalMaybeCount) + "
            "read_external_method(5 as ExternalCount) + "
            "(arithmetic_aliases(10 as LocalCount) as UInt32) + "
            "(bitwise_aliases(10 as LocalCount) as UInt32) + "
            "(signed_alias(4 as LocalSigned) == (-4 as LocalSigned) ? 1 as UInt32 : 0 as UInt32) + "
            "(comparison_alias(2 as ExternalCount) ? 1 as UInt32 : 0 as UInt32) + "
            "(boolean_alias(false as LocalFlag) ? 1 as UInt32 : 0 as UInt32) + "
            "if_alias(true as LocalFlag) + "
            "guard_alias(true as LocalFlag) + "
            "while_alias(true as LocalFlag) + "
            "repeat_alias(false as LocalFlag) + "
            "bool_switch_alias(true as LocalFlag) + "
            "integer_switch_alias(2 as LocalCount) + "
            "low_level_aliases() + "
            "read_external_counts(pass_counts([10 as UInt32, 20 as UInt32] as ExternalCounts)) - "
            "256 as UInt32",
        }
    );
    auto alias_abi_build_plan_path = smoke_temp_root / "alias_abi.obp";
    {
        auto output = std::ofstream(alias_abi_build_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry demo.aliasabiconsumer\n";
        output << "module external.aliasabi alias abi producer.or\n";
        output << "module demo.aliasabiconsumer alias abi consumer.or\n";
    }
    auto alias_abi_executable_path = smoke_temp_root / "alias_abi_build_plan";
    auto alias_abi_build_plan_result = run_build_plan(
        app,
        alias_abi_build_plan_path,
        alias_abi_executable_path
    );
    assert_success_with_empty_stdout(alias_abi_build_plan_result);
    assert(std::system(alias_abi_executable_path.string().c_str()) == 0);

    auto build_cache_path = smoke_temp_root / "build cache";
    auto cached_write_times = std::vector<
        std::pair<std::filesystem::path, std::filesystem::file_time_type>
    > {};
    for (auto const& entry : std::filesystem::directory_iterator(build_cache_path)) {
        if (entry.is_regular_file()) {
            cached_write_times.emplace_back(entry.path(), entry.last_write_time());
        }
    }
    assert(cached_write_times.size() == 12);

    auto cached_build_plan_executable_path = smoke_temp_root / "generic_cached_build_plan";
    auto cached_build_plan_result = run_build_plan(
        app,
        build_plan_path,
        cached_build_plan_executable_path
    );
    assert_success_with_empty_stdout(cached_build_plan_result);
    assert(std::system(cached_build_plan_executable_path.string().c_str()) == 0);
    for (auto const& [cache_path, write_time] : cached_write_times) {
        assert(std::filesystem::last_write_time(cache_path) == write_time);
    }

    {
        auto output = std::ofstream(generic_producer_path, std::ios::app);
        output << "\n";
    }
    auto invalidated_build_plan_executable_path = smoke_temp_root / "generic_invalidated_build_plan";
    auto invalidated_build_plan_result = run_build_plan(
        app,
        build_plan_path,
        invalidated_build_plan_executable_path
    );
    assert_success_with_empty_stdout(invalidated_build_plan_result);
    assert(std::system(invalidated_build_plan_executable_path.string().c_str()) == 0);
    auto invalidated_cache_file_count = std::size_t {};
    for (auto const& entry : std::filesystem::directory_iterator(build_cache_path)) {
        if (entry.is_regular_file()) {
            ++invalidated_cache_file_count;
        }
    }
    assert(invalidated_cache_file_count == 20);

    auto prebuilt_support_path = smoke_temp_root / "prebuilt support.or";
    write_fixture(
        prebuilt_support_path,
        "external.support",
        {
            "public function identity(value: UInt32) -> UInt32",
            "    value",
        }
    );
    auto prebuilt_plan_path = smoke_temp_root / "generic_prebuilt.obp";
    {
        auto output = std::ofstream(prebuilt_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry demo.genericconsumer\n";
        output << "interface external.generics generic_producer.opi\n";
        output << "object external.generics generic_producer.o\n";
        output << "depends external.generics external.support\n";
        output << "library external.generics m\n";
        output << "module external.support prebuilt support.or\n";
        output << "module demo.genericconsumer generic consumer.or\n";
    }
    auto prebuilt_plan_executable_path = smoke_temp_root / "generic_prebuilt_build_plan";
    auto prebuilt_plan_result = run_build_plan(
        app,
        prebuilt_plan_path,
        prebuilt_plan_executable_path
    );
    assert_success_with_empty_stdout(prebuilt_plan_result);
    assert(std::system(prebuilt_plan_executable_path.string().c_str()) == 0);

    {
        auto client = smoke_temp_root / "mixed.or";
        write_fixture(client, "demo.mixed", {
            "import",
            "    choose as select from external.generics",
            "function main() -> UInt32",
            "    let narrow = select(40 as UInt32, 41 as UInt32)",
            "    let wide = select(42 as UInt64, 43 as UInt64)",
            "    narrow == 40 as UInt32 and wide == 42 as UInt64 ? 0 as UInt32 : 1 as UInt32",
        });
        auto requests = smoke_temp_root / "mixed.osr";
        assert_success_with_empty_stdout(run_emit_specialization_requests(app, generic_interface_path, client, requests));
        auto wide_only = smoke_temp_root / "wide.osr";
        std::ofstream(wide_only) << "orison-specialization-requests 1\n"
                                 << "request external.generics choose 1 UInt64 UInt64\n";
        auto plan = smoke_temp_root / "mixed.obp";
        std::ofstream(plan) << "orison-build-plan 1\n"
                            << "entry demo.mixed\n"
                            << "cache mixed_cache\n"
                            << "interface external.generics generic_producer.opi\n"
                            << "object external.generics mixed.o\n"
                            << "module demo.mixed mixed.or\n";
        auto object = smoke_temp_root / "mixed.o";
        auto executable = smoke_temp_root / "mixed";
        // Keep the client fixed and omit each specialization in turn.
        for (auto const& available : {specialization_requests_path, wide_only, requests}) {
            std::array<char const*, 7> args {
                "orisonc", "--specialization-requests", available.c_str(),
                "--emit-object", generic_producer_path.c_str(), "-o", object.c_str()
            };
            assert_success_with_empty_stdout(app.run(args));
            auto result = run_build_plan(app, plan, executable);
            if (available == requests) {
                assert_success_with_empty_stdout(result);
                assert(std::system(executable.c_str()) == 0);
                continue;
            }
            auto missing = available == wide_only ? "UInt32" : "UInt64";
            assert(result.exit_code == 1 && result.stdout_text.empty());
            assert(result.stderr_text ==
                std::string {"error: prebuilt package 'external.generics' is missing specialization 'choose<"} +
                missing + ">' in '" + object.string() +
                "'; rebuild the object with --specialization-requests <file> or use a source module\n");
            assert(!std::filesystem::exists(executable));
        }
    }

    auto invalid_build_plan_path = smoke_temp_root / "invalid.obp";
    {
        auto output = std::ofstream(invalid_build_plan_path);
        output << "orison-build-plan 2\n";
    }
    auto invalid_build_plan_result = run_build_plan(
        app,
        invalid_build_plan_path,
        smoke_temp_root / "invalid_build_plan"
    );
    assert(invalid_build_plan_result.exit_code == 1);
    assert(invalid_build_plan_result.stdout_text.empty());
    assert(
        invalid_build_plan_result.stderr_text.find(
            "unsupported build plan version '2'"
        ) != std::string::npos
    );

    auto incomplete_build_plan_path = smoke_temp_root / "incomplete.obp";
    {
        auto output = std::ofstream(incomplete_build_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry demo.genericconsumer\n";
        output << "module demo.genericconsumer generic consumer.or\n";
    }
    auto incomplete_build_plan_result = run_build_plan(
        app,
        incomplete_build_plan_path,
        smoke_temp_root / "incomplete_build_plan"
    );
    assert(incomplete_build_plan_result.exit_code == 1);
    assert(incomplete_build_plan_result.stdout_text.empty());
    assert(
        incomplete_build_plan_result.stderr_text.find(
            "build plan has no package mapping for imported package 'external.generics' required by "
            "'demo.genericconsumer'"
        ) != std::string::npos
    );

    auto incomplete_prebuilt_plan_path = smoke_temp_root / "incomplete_prebuilt.obp";
    {
        auto output = std::ofstream(incomplete_prebuilt_plan_path);
        output << "orison-build-plan 1\n";
        output << "entry external.generics\n";
        output << "interface external.generics generic_producer.opi\n";
    }
    auto incomplete_prebuilt_plan_result = run_build_plan(
        app,
        incomplete_prebuilt_plan_path,
        smoke_temp_root / "incomplete_prebuilt_build_plan"
    );
    assert(incomplete_prebuilt_plan_result.exit_code == 1);
    assert(incomplete_prebuilt_plan_result.stdout_text.empty());
    assert(
        incomplete_prebuilt_plan_result.stderr_text.find(
            "build plan package 'external.generics' requires either a source module or a prebuilt "
            "interface/object pair"
        ) != std::string::npos
    );

    auto invalid_specialization_requests_path = smoke_temp_root / "invalid.osr";
    {
        auto output = std::ofstream(invalid_specialization_requests_path);
        output << "orison-specialization-requests 2\n";
    }
    auto invalid_specialization_requests_path_text = invalid_specialization_requests_path.string();
    std::array<char const*, 5> invalid_specialization_requests_argv {
        "orisonc",
        "--specialization-requests",
        invalid_specialization_requests_path_text.c_str(),
        "--emit-llvm",
        generic_producer_path_text.c_str(),
    };
    auto invalid_specialization_requests_result = app.run(
        std::span<char const* const>(
            invalid_specialization_requests_argv.data(),
            invalid_specialization_requests_argv.size()
        )
    );
    assert(invalid_specialization_requests_result.exit_code == 1);
    assert(invalid_specialization_requests_result.stdout_text.empty());
    assert(
        invalid_specialization_requests_result.stderr_text.find(
            "unsupported specialization request version '2'"
        ) != std::string::npos
    );

    auto invalid_package_source_path = smoke_temp_root / "invalid_external_types.or";
    write_fixture(
        invalid_package_source_path,
        "external.invalid",
        {
            "public record Invalid",
            "    public value: MissingType",
        }
    );
    auto invalid_package_interface_path = smoke_temp_root / "invalid_external_types.opi";
    auto invalid_package_interface_result = run_emit_package_interface(
        app,
        invalid_package_source_path,
        invalid_package_interface_path
    );
    assert(invalid_package_interface_result.exit_code == 1);
    assert(invalid_package_interface_result.stdout_text.empty());
    assert(invalid_package_interface_result.stderr_text.find("unknown type 'MissingType'") != std::string::npos);
    assert(!std::filesystem::exists(invalid_package_interface_path));

    auto preserved_object = std::string {};
    auto preserved_interface = std::string {};
    auto preserved_requests = std::string {};
    {
        auto input = std::ifstream(object_path, std::ios::in | std::ios::binary);
        preserved_object.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    }
    {
        auto input = std::ifstream(package_interface_path, std::ios::in | std::ios::binary);
        preserved_interface.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    }
    {
        auto input = std::ifstream(specialization_requests_path, std::ios::in | std::ios::binary);
        preserved_requests.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    }

    auto invalid_object_result = run_emit_object(app, invalid_package_source_path, object_path);
    assert(invalid_object_result.exit_code == 1);
    auto invalid_interface_replacement_result = run_emit_package_interface(
        app,
        invalid_package_source_path,
        package_interface_path
    );
    assert(invalid_interface_replacement_result.exit_code == 1);
    auto invalid_requests_result = run_emit_specialization_requests(
        app,
        generic_interface_path,
        invalid_package_source_path,
        specialization_requests_path
    );
    assert(invalid_requests_result.exit_code == 1);
    {
        auto input = std::ifstream(object_path, std::ios::in | std::ios::binary);
        auto contents = std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        assert(contents == preserved_object);
    }
    {
        auto input = std::ifstream(package_interface_path, std::ios::in | std::ios::binary);
        auto contents = std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        assert(contents == preserved_interface);
    }
    {
        auto input = std::ifstream(specialization_requests_path, std::ios::in | std::ios::binary);
        auto contents = std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        assert(contents == preserved_requests);
    }

    auto missing_directory = smoke_temp_root / "orison_missing_object_directory";
    std::filesystem::remove_all(missing_directory);
    auto object_write_failure = run_emit_object(app, scalar_path, missing_directory / "output.o");
    assert(object_write_failure.exit_code == 1);
    assert(object_write_failure.stdout_text.empty());
    assert(object_write_failure.stderr_text == "error: unable to write object file\n");

    auto package_interface_write_path = missing_directory / "output.opi";
    auto package_interface_write_failure =
        run_emit_package_interface(app, package_source_path, package_interface_write_path);
    assert(package_interface_write_failure.exit_code == 1);
    assert(package_interface_write_failure.stdout_text.empty());
    assert(
        package_interface_write_failure.stderr_text ==
        "error: unable to write package interface '" + package_interface_write_path.string() + "'\n"
    );

    auto specialization_requests_write_path = missing_directory / "output.osr";
    auto specialization_requests_write_failure = run_emit_specialization_requests(
        app,
        generic_interface_path,
        generic_consumer_path,
        specialization_requests_write_path
    );
    assert(specialization_requests_write_failure.exit_code == 1);
    assert(specialization_requests_write_failure.stdout_text.empty());
    assert(
        specialization_requests_write_failure.stderr_text ==
        "error: unable to write specialization requests '" +
            specialization_requests_write_path.string() + "'\n"
    );

    auto publication_failure_path = smoke_temp_root / "atomic_publication_failure.o";
    std::filesystem::create_directory(publication_failure_path);
    auto publication_failure = run_emit_object(app, scalar_path, publication_failure_path);
    assert(publication_failure.exit_code == 1);
    assert(publication_failure.stderr_text == "error: unable to write object file\n");
    assert(std::filesystem::is_directory(publication_failure_path));
    for (auto const& entry : std::filesystem::directory_iterator(smoke_temp_root)) {
        assert(
            !entry.path().filename().string().starts_with(
                ".atomic_publication_failure.o.orison-write-"
            )
        );
    }

    auto view_descriptor_path = smoke_temp_root / "view_descriptor_reads.or";
    write_fixture(
        view_descriptor_path,
        "demo.viewdescriptor",
        {
            "function count(values: shared.View<UInt32>) -> IntSize",
            "    values.length()",
            "function first(values: exclusive.View<UInt32>) -> UInt32",
            "    values[0]",
            "function sum(values: shared.View<UInt32>) -> UInt32",
            "    var total = 0 as UInt32",
            "    for item in values",
            "        total = total + item",
            "    total",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto view_descriptor_object_path = smoke_temp_root / "view_descriptor_reads.o";
    auto view_descriptor_object_result =
        run_emit_object(app, view_descriptor_path, view_descriptor_object_path);
    assert_success_with_empty_stdout(view_descriptor_object_result);
    assert(std::filesystem::file_size(view_descriptor_object_path) > 0);

    auto view_descriptor_executable_path = smoke_temp_root / "view_descriptor_reads";
    auto view_descriptor_build_result =
        run_build(app, view_descriptor_path, view_descriptor_executable_path);
    assert_success_with_empty_stdout(view_descriptor_build_result);
    auto view_descriptor_status = std::system(view_descriptor_executable_path.string().c_str());
    assert(WIFEXITED(view_descriptor_status));
    assert(WEXITSTATUS(view_descriptor_status) == 0);

    auto executable_path = smoke_temp_root / "artifact_scalar";
    auto build_result = run_build(app, scalar_path, executable_path);
    assert_success_with_empty_stdout(build_result);
    auto executable_status = std::system(executable_path.string().c_str());
    assert(WIFEXITED(executable_status));
    assert(WEXITSTATUS(executable_status) == 42);

    auto replacement_path = smoke_temp_root / "artifact_replacement.or";
    write_fixture(
        replacement_path,
        "demo.replacement",
        {
            "function main() -> UInt32",
            "    7 as UInt32",
        }
    );
    auto replacement_result = run_build(app, replacement_path, executable_path);
    assert_success_with_empty_stdout(replacement_result);
    auto replacement_status = std::system(executable_path.string().c_str());
    assert(WIFEXITED(replacement_status));
    assert(WEXITSTATUS(replacement_status) == 7);

    auto failed_replacement_path = smoke_temp_root / "artifact_failed_replacement.or";
    write_fixture(
        failed_replacement_path,
        "demo.failedreplacement",
        {
            "package foreign \"c\" library \"orison_missing_link_library\"",
            "    function unavailable() -> Int32",
            "function main() -> UInt32",
            "    0 as UInt32",
        }
    );
    auto failed_replacement_result = run_build(app, failed_replacement_path, executable_path);
    assert(failed_replacement_result.exit_code == 1);
    assert(failed_replacement_result.stdout_text.empty());
    assert(
        failed_replacement_result.stderr_text.find("host linker failed to produce an executable") !=
        std::string::npos
    );
    auto preserved_status = std::system(executable_path.string().c_str());
    assert(WIFEXITED(preserved_status));
    assert(WEXITSTATUS(preserved_status) == 7);

    auto run_result = run_program(app, scalar_path);
    assert_result_with_empty_output(run_result, 42);

    auto run_concurrency_path = smoke_temp_root / "artifact_concurrency.or";
    write_fixture(
        run_concurrency_path,
        "demo.run",
        {
            "async function main() -> UInt32",
            "    let pending = task",
            "        42 as UInt32",
            "",
            "    await pending",
        }
    );
    auto run_concurrency = run_program(app, run_concurrency_path);
    assert_result_with_empty_output(run_concurrency, 42);

    auto link_failure = run_build(app, scalar_path, missing_directory / "output");
    assert(link_failure.exit_code == 1);
    assert(link_failure.stdout_text.empty());
    assert(link_failure.stderr_text.find("output directory does not exist") != std::string::npos);

    auto file_parent_path = smoke_temp_root / "orison_file_parent";
    {
        auto file_parent = std::ofstream(file_parent_path);
        file_parent << "not a directory\n";
    }
    auto file_parent_failure = run_build(app, scalar_path, file_parent_path / "output");
    assert(file_parent_failure.exit_code == 1);
    assert(file_parent_failure.stdout_text.empty());
    assert(file_parent_failure.stderr_text.find("output path parent is not a directory") != std::string::npos);

    auto directory_output_path = smoke_temp_root / "orison_directory_output";
    std::filesystem::create_directory(directory_output_path);
    auto directory_output_failure = run_build(app, scalar_path, directory_output_path);
    assert(directory_output_failure.exit_code == 1);
    assert(directory_output_failure.stdout_text.empty());
    assert(directory_output_failure.stderr_text.find("output path is a directory") != std::string::npos);

    std::filesystem::remove_all(smoke_temp_root);
    return 0;
}
