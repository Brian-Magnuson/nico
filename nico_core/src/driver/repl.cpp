#include "nico_core/driver/repl.h"

#include "project_config.h"

#include "nico_core/shared/code_file.h"
#include "nico_core/shared/compile_mode.h"
#include "nico_core/shared/diagnostics.h"
#include "nico_core/shared/status.h"

namespace nico {

const std::unordered_map<std::string, REPL::Command> REPL::commands = {
    {":help", Command::Help},
    {":h", Command::Help},
    {":?", Command::Help},
    {":version", Command::Version},
    {":license", Command::License},
    {":discard", Command::Discard},
    {":reset", Command::Reset},
    {":exit", Command::Exit},
    {":quit", Command::Exit},
    {":q", Command::Exit}
};

void REPL::discard(bool with_warning) {
    input.clear();
    continue_mode = false;
    if (with_warning) {
        *out << "Input discarded.\n";
        *out << "Warning: REPL state was modified. Proceed with caution.\n";
        *out << "Use `:reset` to clear the state.\n";
        use_caution = true;
    }
    else {
        *out << "Input discarded." << std::endl;
    }
}

void REPL::reset() {
    input.clear();
    reusable_context = std::nullopt;
    jit->reset();
    *out << "REPL state has been reset.\n";
    continue_mode = false;
    use_caution = false;
}

void REPL::print_version() {
    *out << nico::config::nico_version << "\n";
}

void REPL::print_header() {
    *out << "Nico " << nico::config::nico_version << "\n";
    *out << "Copyright (c) 2024 Brian Magnuson\n";
    *out << "Use ':help' for help and ':exit' to quit.\n";
}

void REPL::print_help() {
    *out << R"(Nico REPL Help
Available commands:
:help       Show this help message. (Also :h or :?)
:version    Show the REPL version.
:license    Show the LICENSE file.
:reset      Reset the REPL state, clearing all variables and definitions. 
:discard    Discard the current input.
:exit       Exit the REPL. (Also :quit or :q)
)";
}

void REPL::print_license() {
    // Note: This is a temporary solution. Eventually, we should read the
    // LICENSE file from its file.
    *out << R"(MIT License
Copyright (c) 2024 Brian Magnuson

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
)";
}

void REPL::print_prompt() {
    if (continue_mode) {
        *out << colorize::gray << ".. " << colorize::reset;
    }
    else if (use_caution) {
        *out << colorize::yellow << ">> " << colorize::reset;
    }
    else {
        *out << colorize::green << ">> " << colorize::reset;
    }
}

void REPL::run(std::istream& in, std::ostream& out) {
    REPL repl(in, out);
    repl.run_repl();
}

void REPL::handle_command(Command cmd) {
    switch (cmd) {
    case Command::Help:
        print_help();
        break;
    case Command::Version:
        print_version();
        break;
    case Command::License:
        print_license();
        break;
    case Command::Discard:
        discard();
        break;
    case Command::Reset:
        reset();
        break;
    case Command::Exit:
        *out << "Exiting REPL..." << std::endl;
        exit(0);
    default:
        panic("Unknown REPL command.");
        break;
    }
}

void REPL::run_repl() {
    print_header();

    // TODO: Extract the while-loop part for a non-interactive REPL mode, which
    // will be useful for testing.

    while (true) {
        print_prompt();
        Diagnostics::inst().reset();
        std::string line;
        if (!std::getline(*in, line)) {
            // Exit REPL on EOF (Ctrl+D)
            *out << "\nExiting REPL..." << std::endl;
            break;
        }
        else if (commands.find(line) != commands.end()) {
            handle_command(commands.at(line));
            continue;
        }
        // If the input is not a command, append it to the current input.
        input += line;
        // Put the input in a CodeFile.
        std::shared_ptr<CodeFile> code_file =
            CodeFile::from_string(std::move(input), "<stdin>");

        // Compile the CodeFile.
        if (!reusable_context.has_value()) {
            reusable_context =
                FrontendContext::create(code_file, CompileMode::REPL);
        }
        else {
            reusable_context.value()->set_code_file_for_next_repl_iteration(
                code_file
            );
        }
        frontend.compile(reusable_context.value());

        if (IS_VARIANT(reusable_context.value()->status, Status::Ok)) {
            // If the input compiled successfully, add the module to the JIT and
            // run the main function.
            auto err = jit->add_module_and_context(
                std::move(reusable_context.value()->mod_ctx)
            );
            auto result = jit->run_script_func(
                reusable_context.value()->get_script_fn_symbol()
            );

            input.clear();
            continue_mode = false;
        }
        else if (
            WITH_VARIANT(
                reusable_context.value()->status,
                Status::Pause,
                pause_state
            )
        ) {
            if (pause_state->request == Request::Input) {
                continue_mode = true;
                input += "\n";
            }
            else if (pause_state->request == Request::Discard) {
                discard();
            }
            else if (pause_state->request == Request::DiscardWarn) {
                discard(true);
            }
        }
        else if (IS_VARIANT(reusable_context.value()->status, Status::Error)) {
            // An error occurred; reset the input.
            *out << "Error occurred; exiting REPL..." << std::endl;
            break;
        }
    }
}

} // namespace nico
