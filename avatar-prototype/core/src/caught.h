// What went wrong, inside a catch (...).
//
// `catch (const std::exception& e)` does not do in the iPhone app: one of the libraries linked into it brings its own copy
// of std::exception's type, the system's std::runtime_error is not derived from that copy, and the error goes past the
// catch and ends the app (found on 21 December 2026, when a video's lens could not be found). So the shared code catches
// everything and asks here, where the kinds of error it throws are named.
#pragma once

#include <exception>
#include <new>
#include <stdexcept>
#include <string>

namespace avc {

class Caught {
public:
    Caught() {
        try { throw; }
        catch (const std::runtime_error& e) { words = e.what(); }
        catch (const std::logic_error& e) { words = e.what(); }
        catch (const std::bad_alloc&) { words = "out of memory"; }
        catch (const std::exception& e) { words = e.what(); }
        catch (...) { words = "unknown error"; }
    }
    const char* what() const { return words.c_str(); }

private:
    std::string words;
};

} // namespace avc
