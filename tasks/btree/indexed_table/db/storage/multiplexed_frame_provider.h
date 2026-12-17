#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>

#include "db/storage/file.h"
#include "db/storage/frame.h"
#include "db/storage/frame_provider.h"

namespace db {

class MultiplexedFrameProvider : public IFrameProvider {
 public:
  std::shared_ptr<IFrame> GetFrame(FrameId id) override {
    auto it = files_.find(id.table_id);
    if (it == files_.end()) {
      return nullptr;
    }
    return it->second->GetFrame(id);
  }

  void AddFile(uint16_t namespace_id, const std::shared_ptr<SlicedFile>& file) {
    auto [it, inserted] = files_.emplace(namespace_id, std::make_shared<FileFrameProvider>(file));
    if (!inserted) {
      throw std::logic_error("frame namespace " + std::to_string(namespace_id) + " is already in use");
    }
  }

  void RemoveFile(uint16_t namespace_id) { files_.erase(namespace_id); }

 private:
  std::map<uint16_t, std::shared_ptr<FileFrameProvider>> files_;
};

}  // namespace db
