#include "Analyzer.h"
#include "Evaluator.h"
#include "Exception.h"
#include "Expander.h"
#include "Reader.h"

#include <cctype>
#include <cstdio>
#include <exception>
#include <iostream>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {
    constexpr int end_of_input = std::char_traits<char>::eof();

    bool has_terminal_input()
    {
#ifdef _WIN32
        return _isatty(_fileno(stdin)) != 0;
#else
        return isatty(fileno(stdin)) != 0;
#endif
    }

    void discard_line(Reader::CharStream& input){
        for (int ch = input.get(); ch != '\n' && ch != end_of_input; ch = input.get()) {

        }
    }

    bool skip_trivia(Reader::CharStream& input) {
        for (int ch = input.peek(); ch != end_of_input; ch = input.peek()) {
            if (std::isspace(static_cast<unsigned char>(ch))) {
                input.get();
            } else if (ch == ';') {
                discard_line(input);
            } else {
                return true;
            }
        }
        return false;
    }
}

int main()
{
    // Bonus A: proper tail recursion.
    const bool interactive = has_terminal_input();
    Reader::CharStream input(std::cin);
    Frame::CompileEnv compile_env;
    const auto global_env = Evaluator::make_global_environment(compile_env);
    Expander::Expander expander;
    
    while (true) {
        if (interactive) {
            std::cout << "scheme> " << std::flush;
        }
        if (!skip_trivia(input)) {
            break;
        }

        try {
            const auto datum = Reader::read_datum(input);
            const auto expanded = expander.expand_top_level(datum);
            if (!expanded) {
                continue;
            }
            expander.register_aliases(compile_env);
            const auto ast = Analyzer::analyze(*expanded, compile_env);
            const auto result = Evaluator::evaluate(*ast, *global_env, true);

            if (result.getType() != Datum_Utility::Datum_Type::D_Void) {
                result.base->write(std::cout);
                std::cout << '\n';
            }
        } catch (const SchemeException::Reader_Error& error) {
            std::cerr << "Reader error: " << error.what() << '\n';
            discard_line(input);
        } catch (const std::exception& error) {
            while (compile_env.local_vars.size() > global_env->slot_count()) {
                compile_env.remove_last();
            }
            std::cerr << "Error: " << error.what() << '\n';
        }
    }

    return 0;
}
