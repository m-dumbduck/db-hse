#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace db {

using LogicalPageId = uint32_t;
using PhysicalPageId = uint64_t;
using ShadowPage = std::vector<uint8_t>;

struct ShadowRoot {
  std::vector<PhysicalPageId> pages;

  bool operator==(const ShadowRoot&) const = default;
};

class IShadowStorage {
 public:
  virtual ShadowPage ReadPage(PhysicalPageId page_id) const = 0;

  virtual PhysicalPageId WriteNewPage(const ShadowPage& page) = 0;

  virtual void Flush() = 0;

  virtual ShadowRoot ReadRoot() const = 0;
  virtual void AtomicWriteRoot(const ShadowRoot& root) = 0;

  virtual ~IShadowStorage() = default;
};

class IShadowPaging {
 public:
  virtual void Begin() = 0;

  virtual ShadowPage Read(LogicalPageId page_id) const = 0;
  virtual void Write(LogicalPageId page_id, ShadowPage page) = 0;

  virtual void Commit() = 0;
  virtual void Abort() = 0;

  virtual ~IShadowPaging() = default;
};

std::shared_ptr<IShadowPaging> MakeShadowPaging(std::shared_ptr<IShadowStorage> storage);

}  // namespace db
