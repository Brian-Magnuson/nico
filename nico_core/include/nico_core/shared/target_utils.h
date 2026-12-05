#ifndef NICO_TARGET_UTILS_H
#define NICO_TARGET_UTILS_H

#include <memory>
#include <optional>

#include <llvm/Target/TargetMachine.h>

namespace nico::target_utils {

/**
 * @brief Creates a new LLVM TargetMachine for the host machine.
 *
 * If the target machine cannot be created, an error is reported and
 * std::nullopt is returned.
 *
 * @return std::optional<std::unique_ptr<llvm::TargetMachine>> The created
 * target machine, or std::nullopt if the target machine could not be created.
 */
std::optional<std::unique_ptr<llvm::TargetMachine>> create_target_machine();

} // namespace nico::target_utils

#endif // NICO_TARGET_UTILS_H
