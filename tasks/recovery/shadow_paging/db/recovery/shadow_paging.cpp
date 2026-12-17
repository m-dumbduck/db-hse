#include "db/recovery/shadow_paging.h"

#include <map>
#include <stdexcept>
#include <utility>

#include "db/common/macro.h"

namespace db {
namespace {



class ShadowPaging : public IShadowPaging {
 public:
  ShadowPaging(std::shared_ptr<IShadowStorage> storage) : storage_(storage) {
  }

  void Begin() override {
    if (active_) {
      throw std::runtime_error("transaction already active");
    }
    root_ = storage_->ReadRoot();
    active_ = true;
  }

  ShadowPage Read(LogicalPageId page_id) const override {
    CheckActive();
    auto local = changes_.find(page_id);
    if (local != changes_.end()) {
      return local->second;
    }
    return storage_->ReadPage(root_.pages[page_id]);
  }

  void Write(LogicalPageId page_id, ShadowPage page) override {
    CheckActive();
    changes_[page_id] = page;
  }

  void Commit() override {
    CheckActive();
    ShadowRoot new_root = root_;
    for (const auto& [page_id, page] : changes_) {
      new_root.pages[page_id] = storage_->WriteNewPage(page);
    }
    storage_->Flush();
    storage_->AtomicWriteRoot(new_root);
    changes_.clear();
    active_ = false;
  }

  void Abort() override {
    CheckActive();
    changes_.clear();
    active_ = false;
  }

 private:
  void CheckActive() const {
    if (!active_) {
      throw std::runtime_error("no active transaction");
    }
  }

  std::shared_ptr<IShadowStorage> storage_;
  bool active_ = false;
  ShadowRoot root_;
  std::map<LogicalPageId, ShadowPage> changes_;
};





}  // namespace

std::shared_ptr<IShadowPaging> MakeShadowPaging(std::shared_ptr<IShadowStorage> storage) {
  return std::make_shared<ShadowPaging>(storage);
}

}  // namespace db
