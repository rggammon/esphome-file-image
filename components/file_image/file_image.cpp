#include "file_image.h"

#include "esphome/components/runtime_image/image_decoder.h"
#include "esphome/core/log.h"

#include <algorithm>
#include <cinttypes>
#include <cstring>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>

namespace esphome::file_image {

static const char *const TAG = "file_image";

FileImage::FileImage(const std::string &path, int width, int height, runtime_image::ImageFormat format,
                     image::ImageType type, image::Transparency transparency, image::Image *placeholder,
                     uint32_t buffer_size, bool is_big_endian)
    : RuntimeImage(format, type, transparency, placeholder, is_big_endian, width, height),
      path_(path),
      read_buffer_initial_size_(buffer_size) {}

void FileImage::setup() {
  // Load once after boot. Deferred to the first loop() so that any filesystem
  // component (e.g. the SD card) has finished mounting in its own setup().
  this->pending_initial_load_ = true;
}

std::string FileImage::next_file_in_dir_(const std::string &dir) {
  DIR *handle = opendir(dir.c_str());
  if (handle == nullptr) {
    ESP_LOGE(TAG, "Could not open directory: %s", dir.c_str());
    return "";
  }

  std::vector<std::string> files;
  struct dirent *entry;
  while ((entry = readdir(handle)) != nullptr) {
    // Skip hidden entries ("." / ".." and dotfiles).
    if (entry->d_name[0] == '.') {
      continue;
    }
    files.emplace_back(entry->d_name);
  }
  closedir(handle);

  if (files.empty()) {
    ESP_LOGW(TAG, "No files found in directory: %s", dir.c_str());
    return "";
  }

  // Sort for a stable, predictable slideshow order.
  std::sort(files.begin(), files.end());

  const std::string &chosen = files[this->dir_index_ % files.size()];
  this->dir_index_ = (this->dir_index_ + 1) % files.size();

  std::string full = dir;
  if (!full.empty() && full.back() != '/') {
    full += '/';
  }
  full += chosen;
  return full;
}

std::string FileImage::resolve_file_() {
  struct stat st;
  if (stat(this->path_.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
    return this->next_file_in_dir_(this->path_);
  }
  return this->path_;
}

void FileImage::update() {
  if (this->is_decoding()) {
    ESP_LOGW(TAG, "Image already being loaded");
    return;
  }

  if (this->path_.empty()) {
    ESP_LOGE(TAG, "Path is empty");
    this->load_error_callback_.call();
    return;
  }

  std::string file_path = this->resolve_file_();
  if (file_path.empty()) {
    this->load_error_callback_.call();
    return;
  }

  ESP_LOGD(TAG, "Loading image from %s", file_path.c_str());
  this->file_ = fopen(file_path.c_str(), "rb");
  if (this->file_ == nullptr) {
    ESP_LOGE(TAG, "Could not open file: %s", file_path.c_str());
    this->load_error_callback_.call();
    return;
  }

  // Determine the file size so the decoder can be sized correctly.
  size_t file_size = 0;
  if (fseek(this->file_, 0, SEEK_END) == 0) {
    long pos = ftell(this->file_);
    if (pos > 0) {
      file_size = static_cast<size_t>(pos);
    }
    fseek(this->file_, 0, SEEK_SET);
  }

  if (!this->begin_decode(file_size)) {
    ESP_LOGE(TAG, "Failed to initialize decoder for format %d", this->get_format());
    this->close_file_();
    this->load_error_callback_.call();
    return;
  }

  // Work out how big the read buffer must be. JPEG must be fully buffered before
  // it can be decoded; other formats stream in chunks of the configured size.
  size_t needed = this->read_buffer_initial_size_;
  if (this->get_format() == runtime_image::JPEG && file_size > needed) {
    needed = file_size;
  }

  ESP_LOGD(TAG, "File size %zu, read buffer needs %zu bytes (largest free block %zu)", file_size, needed,
           this->allocator_.get_max_free_block_size());

  // (Re)allocate the buffer if it is not big enough. Use RAMAllocator rather than
  // make_unique so large images land in PSRAM and an allocation failure returns
  // nullptr instead of aborting (C++ exceptions are disabled in this build).
  if (this->read_buffer_ == nullptr || this->read_buffer_size_ < needed) {
    if (this->read_buffer_ != nullptr) {
      this->allocator_.deallocate(this->read_buffer_, this->read_buffer_size_);
      this->read_buffer_ = nullptr;
      this->read_buffer_size_ = 0;
    }
    this->read_buffer_ = this->allocator_.allocate(needed);
    if (this->read_buffer_ == nullptr) {
      ESP_LOGE(TAG, "Could not allocate %zu bytes for the image buffer", needed);
      this->close_file_();
      this->load_error_callback_.call();
      return;
    }
    this->read_buffer_size_ = needed;
  }

  this->unread_ = 0;
  this->start_time_ = millis();
  this->enable_loop();
}

void FileImage::loop() {
  if (this->pending_initial_load_) {
    this->pending_initial_load_ = false;
    this->update();
    return;
  }

  if (!this->is_decoding()) {
    // Nothing to do until the next update()/action.
    this->disable_loop();
    return;
  }

  if (this->file_ == nullptr) {
    ESP_LOGE(TAG, "File handle lost while decoding");
    this->close_file_();
    this->load_error_callback_.call();
    return;
  }

  // Top up the buffer from the file. Read at most one chunk per loop() iteration
  // so a large file (e.g. a multi-megabyte JPEG that must be fully buffered before
  // it can be decoded) is read incrementally instead of in one giant fread. A long
  // blocking read starves the task watchdog on the loop task and resets the device,
  // and it stalls every other component for the duration of the read.
  if (this->unread_ < this->read_buffer_size_ && feof(this->file_) == 0) {
    size_t space = this->read_buffer_size_ - this->unread_;
    size_t chunk = std::min<size_t>(space, this->read_buffer_initial_size_);
    size_t len = fread(this->read_buffer_ + this->unread_, 1, chunk, this->file_);
    this->unread_ += len;
    ESP_LOGV(TAG, "Read %zu bytes (%zu/%zu buffered)", len, this->unread_, this->read_buffer_size_);
    if (len == 0 && ferror(this->file_) != 0) {
      ESP_LOGE(TAG, "Error reading file");
      this->close_file_();
      this->load_error_callback_.call();
      return;
    }
  }

  // Feed whatever is buffered to the decoder.
  if (this->unread_ > 0) {
    int consumed = this->feed_data(this->read_buffer_, this->unread_);
    if (consumed < 0) {
      ESP_LOGE(TAG, "Error decoding image: %s", runtime_image::decode_error_to_string(consumed));
      this->close_file_();
      this->load_error_callback_.call();
      return;
    }
    if (consumed > 0) {
      std::memmove(this->read_buffer_, this->read_buffer_ + consumed, this->unread_ - consumed);
      this->unread_ -= consumed;
    }
  }

  // Done when the decoder says so, or when the whole file has been consumed.
  if (this->is_decode_finished() || (feof(this->file_) != 0 && this->unread_ == 0)) {
    this->end_decode();
    ESP_LOGD(TAG, "Image loaded in %" PRIu32 " ms", millis() - this->start_time_);
    this->close_file_();
    this->disable_loop();
    this->load_finished_callback_.call();
  }
}

void FileImage::close_file_() {
  // Abort an in-progress decode to free decoder resources. After a successful
  // end_decode() this is a no-op, so the decoded image buffer is retained.
  if (this->is_decoding()) {
    RuntimeImage::release();
  }
  if (this->file_ != nullptr) {
    fclose(this->file_);
    this->file_ = nullptr;
  }
  this->unread_ = 0;
  this->disable_loop();
}

void FileImage::release() {
  this->close_file_();
  RuntimeImage::release();
}

FileImage::~FileImage() {
  if (this->read_buffer_ != nullptr) {
    this->allocator_.deallocate(this->read_buffer_, this->read_buffer_size_);
    this->read_buffer_ = nullptr;
  }
}

void FileImage::dump_config() {
  ESP_LOGCONFIG(TAG, "FileImage:");
  ESP_LOGCONFIG(TAG, "  Path: %s", this->path_.c_str());
  LOG_UPDATE_INTERVAL(this);
}

}  // namespace esphome::file_image
