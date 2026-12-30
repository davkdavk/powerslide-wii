#include "CrashNote.h"

#if defined(__linux__) && !defined(__ANDROID__)

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <execinfo.h>
#include <fcntl.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>
#include <X11/Xlib.h>

extern "C" char etext, __executable_start;

namespace
{
    void write(int file, const char* text) { if(::write(file, text, strlen(text)) < 0) {} }

    // Where it was, and what on the stack looks like a way back into the program. After a jump to nowhere that is all there is.
    const greg_t* sPlace = NULL;

    void place(int file)
    {
#if defined(__x86_64__)
        char line[64];
        snprintf(line, sizeof(line), "at %llx, reached for %llx\n", sPlace[REG_RIP], sPlace[REG_CR2]);
        write(file, line);
        const size_t* stack = reinterpret_cast<const size_t*>(sPlace[REG_RSP] & ~7ll);
        int found = 0;
        for(int q = 0; q < 400 && found < 40; ++q)
        {
            // Asks the system to read it, which can't crash.
            size_t word = 0;
            iovec to = {&word, sizeof(word)}, from = {const_cast<size_t*>(stack + q), sizeof(word)};
            if(process_vm_readv(getpid(), &to, 1, &from, 1, 0) != sizeof(word))
                break;
            if(word > reinterpret_cast<size_t>(&__executable_start) && word < reinterpret_cast<size_t>(&etext))
            {
                snprintf(line, sizeof(line), "%llx ", static_cast<unsigned long long>(word));
                write(file, line);
                ++found;
            }
        }
        write(file, "\n");
#endif
    }

    void note(const char* what)
    {
        void* calls[64];
        const int count = backtrace(calls, 64);
        const int file = open("PowerslideOnline-crash.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        const int files[] = {file, 2};
        for(int q = 0; q < 2; ++q)
        {
            if(files[q] < 0)
                continue;
            write(files[q], "PowerslideOnline went down: ");
            write(files[q], what);
            write(files[q], "\nbuilt " __DATE__ " " __TIME__ "\n");
            if(sPlace)
                place(files[q]);
            backtrace_symbols_fd(calls, count, files[q]);
        }
        if(file >= 0)
            close(file);
    }

    void onSignal(int number, siginfo_t*, void* context)
    {
        sPlace = static_cast<const ucontext_t*>(context)->uc_mcontext.gregs;
        signal(number, SIG_DFL);
        note(number == SIGSEGV ? "bad memory (SIGSEGV)" : number == SIGABRT ? "abort (SIGABRT)" : number == SIGFPE ? "bad sum (SIGFPE)" :
             number == SIGILL ? "bad instruction (SIGILL)" : "bus error (SIGBUS)");
        raise(number);
    }

    void onTerminate()
    {
        char text[600] = "an exception nobody caught";
        try
        {
            if(std::current_exception())
                std::rethrow_exception(std::current_exception());
        }
        catch(const std::exception& e)
        {
            snprintf(text, sizeof(text), "exception: %s", e.what());
        }
        catch(...)
        {
        }
        note(text);
        signal(SIGABRT, SIG_DFL);
        abort();
    }

    // Xlib ends the program for any of these. None of them is worth that.
    int onXError(Display* display, XErrorEvent* e)
    {
        char text[200] = {0}, line[300];
        XGetErrorText(display, e->error_code, text, sizeof(text) - 1);
        snprintf(line, sizeof(line), "X error: %s, request %d.%d\n", text, e->request_code, e->minor_code);
        write(2, line);
        return 0;
    }
}

void installCrashNote()
{
    void* warm[2];
    backtrace(warm, 2);// loads what it needs now, not in the middle of a crash
    const int numbers[] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS};
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = onSignal;
    action.sa_flags = SA_SIGINFO;
    for(int q = 0; q < 5; ++q)
        sigaction(numbers[q], &action, NULL);
    std::set_terminate(onTerminate);
    XSetErrorHandler(onXError);
}

#else

void installCrashNote() {}

#endif
