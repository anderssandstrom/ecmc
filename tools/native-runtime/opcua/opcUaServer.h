#pragma once
#include <csignal>
class ecmcNativePort;
// Runs on the non-RT host thread until a termination signal is received.
int ecmcOpcUaServe(ecmcNativePort &, const volatile std::sig_atomic_t &stop, bool readOnly = false);
