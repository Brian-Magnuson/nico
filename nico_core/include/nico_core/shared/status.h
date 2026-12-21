#ifndef NICO_CORE_STATUS_H
#define NICO_CORE_STATUS_H

namespace nico {

/**
 * @brief The status of the compiler context after a compilation step.
 *
 */
enum class Status {
    // The compiler executed successfully and can continue.
    OK,
    // The compiler is terminating normally.
    Terminating,
    // The compiler is waiting for more input from the user.
    WaitingForInput,
    // The compiler encountered an error that can be fully recovered from
    // without resetting.
    ErrorRecoverable,
    // The compiler encountered an error that can be partially recovered from,
    // but the state may be inconsistent.
    // A reset is recommended to ensure a clean state.
    ErrorPartiallyRecoverable,
    // The compiler encountered an unrecoverable error and must terminate.
    ErrorFatal
};

} // namespace nico

#endif // NICO_CORE_STATUS_H
