#pragma once

#include "mist/crypto.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mist {

using TransferProgress = std::function<void(std::uint64_t, std::uint64_t)>;

std::string sanitize_file_name(const std::string& name);
void validate_file_offer(const Json& offer);

class FileTransferManager {
public:
	FileTransferManager();
	~FileTransferManager();

	FileTransferManager(const FileTransferManager&) = delete;
	FileTransferManager& operator=(const FileTransferManager&) = delete;

	Json provide(const std::string& file_path, const std::vector<std::uint8_t>& session_key,
		std::int64_t session_expires_at = 0);
	Json download(const Json& offer, const std::vector<std::uint8_t>& session_key,
		const std::string& destination_directory, TransferProgress progress = {});
	void cancel(const std::string& transfer_id);
	void stop();

private:
	class Impl;
	std::unique_ptr<Impl> impl_;
};

}
