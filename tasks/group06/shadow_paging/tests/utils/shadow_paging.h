#pragma once

#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

#include "db/recovery/shadow_paging.h"

namespace db::test {

class TestShadowStorage : public IShadowStorage {
 public:
  explicit TestShadowStorage(std::vector<ShadowPage> initial_pages) {
    for (auto& page : initial_pages) {
      PhysicalPageId page_id = next_page_id_++;
      durable_pages_.emplace(page_id, std::move(page));
      durable_root_.pages.push_back(page_id);
    }
  }

  ShadowPage ReadPage(PhysicalPageId page_id) const override { return durable_pages_.at(page_id); }

  PhysicalPageId WriteNewPage(const ShadowPage& page) override {
    PhysicalPageId page_id = next_page_id_++;
    pending_pages_.emplace(page_id, page);
    MaybeCrash();
    return page_id;
  }

  void Flush() override {
    for (auto& [page_id, page] : pending_pages_) {
      durable_pages_.emplace(page_id, std::move(page));
    }
    pending_pages_.clear();
    MaybeCrash();
  }

  ShadowRoot ReadRoot() const override { return durable_root_; }

  void AtomicWriteRoot(const ShadowRoot& root) override {
    for (PhysicalPageId page_id : root.pages) {
      if (!durable_pages_.contains(page_id)) {
        throw std::runtime_error("root references a non-durable page");
      }
    }

    durable_root_ = root;
    MaybeCrash();
  }

  void CrashAfterOperation(size_t operation_number) {
    crash_after_operation_ = operation_number;
    operations_ = 0;
  }

  void Crash() {
    pending_pages_.clear();
    crash_after_operation_ = 0;
  }

  const ShadowRoot& DurableRoot() const { return durable_root_; }
  const ShadowPage& DurablePage(PhysicalPageId page_id) const { return durable_pages_.at(page_id); }

 private:
  void MaybeCrash() {
    ++operations_;
    if (crash_after_operation_ == operations_) {
      throw std::runtime_error("simulated crash");
    }
  }

  PhysicalPageId next_page_id_ = 1;
  std::map<PhysicalPageId, ShadowPage> durable_pages_;
  std::map<PhysicalPageId, ShadowPage> pending_pages_;
  ShadowRoot durable_root_;

  size_t operations_ = 0;
  size_t crash_after_operation_ = 0;
};

}  // namespace db::test
