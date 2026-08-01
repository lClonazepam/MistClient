#include "mist/file_transfer.h"
#include "mist/base64.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {

void require(bool condition, const char* message) {
	if (!condition) throw std::runtime_error(message);
}

}

int main(int argc, char* argv[]) {
	std::filesystem::path root;
	try {
		if (argc == 5 && std::string(argv[1]) == "--serve") {
			const auto key = mist::randombytes(32);
			mist::FileTransferManager sender;
			const auto offer = sender.provide(argv[2], key);
			const auto offer_path = std::filesystem::u8path(argv[3]);
			const auto done_path = std::filesystem::u8path(argv[4]);
			std::ofstream output(offer_path, std::ios::binary | std::ios::trunc);
			output << mist::Json{{"key", mist::base64_encode(key)}, {"offer", offer}}.dump();
			output.close();
			for (int second = 0; second < 120 && !std::filesystem::exists(done_path); ++second) {
				std::this_thread::sleep_for(std::chrono::seconds(1));
			}
			return 0;
		}
		if (argc == 4 && std::string(argv[1]) == "--receive") {
			std::ifstream input(std::filesystem::u8path(argv[2]), std::ios::binary);
			const auto bundle = mist::Json::parse(input);
			mist::FileTransferManager receiver;
			const auto result = receiver.download(bundle.at("offer"),
				mist::base64_decode(bundle.at("key").get<std::string>()), argv[3]);
			std::cout << result.dump() << '\n';
			return 0;
		}
		root = std::filesystem::temp_directory_path() /
			("mist-transfer-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		const auto source_directory = root / "source";
		const auto destination_directory = root / "destination";
		std::filesystem::create_directories(source_directory);
		std::filesystem::create_directories(destination_directory);
		const auto source = source_directory / "sample.bin";
		{
			std::ofstream output(source, std::ios::binary);
			for (int index = 0; index < 700000; ++index) output.put(static_cast<char>((index * 31) & 0xff));
		}

		const auto key = mist::randombytes(32);
		mist::FileTransferManager sender;
		mist::FileTransferManager receiver;
		auto offer = sender.provide(source.u8string(), key);
		mist::validate_file_offer(offer);
		std::uint64_t last_progress = 0;
		const auto result = receiver.download(offer, key, destination_directory.u8string(),
			[&last_progress](std::uint64_t current, std::uint64_t) { last_progress = current; });
		const auto downloaded = std::filesystem::u8path(result.at("path").get<std::string>());
		require(std::filesystem::file_size(downloaded) == std::filesystem::file_size(source), "download_size_mismatch");
		require(last_progress == std::filesystem::file_size(source), "download_progress_incomplete");
		std::ifstream left(source, std::ios::binary);
		std::ifstream right(downloaded, std::ios::binary);
		require(std::equal(std::istreambuf_iterator<char>(left), {}, std::istreambuf_iterator<char>(right)),
			"download_content_mismatch");
		left.close();
		right.close();

		auto relay_only = offer;
		relay_only["endpoints"] = mist::Json::array();
		relay_only["relay"] = mist::Json{{"mode", "server"}, {"transfer_id", offer.at("transfer_id")}};
		mist::validate_file_offer(relay_only);
		const auto relayed = receiver.download(relay_only, key, destination_directory.u8string(), {},
			[&sender, id = offer.at("transfer_id").get<std::string>()](std::uint64_t index) {
				return sender.relay_chunk(id, index);
			});
		const auto relay_downloaded = std::filesystem::u8path(relayed.at("path").get<std::string>());
		std::ifstream relay_left(source, std::ios::binary);
		std::ifstream relay_right(relay_downloaded, std::ios::binary);
		require(std::equal(std::istreambuf_iterator<char>(relay_left), {}, std::istreambuf_iterator<char>(relay_right)),
			"relay_download_content_mismatch");
		relay_left.close();
		relay_right.close();

		auto no_route = offer;
		no_route["endpoints"] = mist::Json::array();
		bool no_route_rejected = false;
		try { mist::validate_file_offer(no_route); }
		catch (...) { no_route_rejected = true; }
		require(no_route_rejected, "route_less_offer_not_rejected");

		auto invalid_token = offer;
		invalid_token["token"] = std::string(43, 'x');
		bool token_rejected = false;
		try {
			receiver.download(invalid_token, key, destination_directory.u8string());
		}
		catch (...) {
			token_rejected = true;
		}
		require(token_rejected, "invalid_token_not_rejected");
		auto loopback = offer;
		loopback["endpoints"] = mist::Json::array({"http://127.0.0.1:1"});
		bool loopback_rejected = false;
		try { mist::validate_file_offer(loopback); }
		catch (...) { loopback_rejected = true; }
		require(loopback_rejected, "loopback_endpoint_not_rejected");

		auto invalid_hash = offer;
		invalid_hash["sha256"] = std::string(64, '0');
		bool hash_rejected = false;
		try {
			receiver.download(invalid_hash, key, destination_directory.u8string());
		}
		catch (...) {
			hash_rejected = true;
		}
		require(hash_rejected, "hash_mismatch_not_rejected");

		auto expired = offer;
		expired["expires_at"] = 1;
		bool expiry_rejected = false;
		try {
			mist::validate_file_offer(expired);
		}
		catch (...) {
			expiry_rejected = true;
		}
		require(expiry_rejected, "expired_offer_not_rejected");
		require(mist::sanitize_file_name("../bad?.txt") == "bad_.txt", "filename_not_sanitized");
		require(mist::sanitize_file_name("CON.txt") == "_CON.txt", "reserved_filename_not_sanitized");

		sender.stop();
		const auto restarted_offer = sender.provide(source.u8string(), key);
		mist::validate_file_offer(restarted_offer);
		sender.cancel(restarted_offer.at("transfer_id").get<std::string>());
		sender.stop();
		receiver.stop();
		std::filesystem::remove_all(root);
		std::cout << "file_transfer_test: ok\n";
		return 0;
	}
	catch (const std::exception& error) {
		std::error_code ignored;
		if (!root.empty()) std::filesystem::remove_all(root, ignored);
		std::cerr << "file_transfer_test: " << error.what() << '\n';
		return 1;
	}
}
