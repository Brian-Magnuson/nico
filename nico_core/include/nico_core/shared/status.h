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

namespace statuses {

/**
 * @brief Whether the given status indicates that the compiler should terminate.
 *
 * Currently, only two statuses indicate termination: `Terminating` (for normal
 * termination) and `ErrorFatal` (for fatal errors).
 *
 * @param status The status to check.
 * @return bool True if the status indicates termination, false otherwise.
 */
inline bool should_terminate(Status status) {
    return status == Status::Terminating || status == Status::ErrorFatal;
}

} // namespace statuses

} // namespace nico

#endif // NICO_CORE_STATUS_H
