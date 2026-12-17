#include <memory>
#include <stdexcept>
#include <vector>

#include "db/recovery/shadow_paging.h"
#include "gtest/gtest.h"
#include "tests/utils/shadow_paging.h"

namespace db {
namespace {

using test::TestShadowStorage;

TEST(ShadowPaging, CommitPublishesNewPage) {
  auto storage = std::make_shared<TestShadowStorage>(std::vector<ShadowPage>{{1}, {2}});
  ShadowRoot old_root = storage->DurableRoot();
  auto database = MakeShadowPaging(storage);

  database->Begin();
  database->Write(0, ShadowPage{3});
  EXPECT_EQ(database->Read(0), ShadowPage{3});
  database->Commit();

  ShadowRoot new_root = storage->DurableRoot();
  EXPECT_NE(new_root.pages[0], old_root.pages[0]);
  EXPECT_EQ(new_root.pages[1], old_root.pages[1]);
  EXPECT_EQ(storage->DurablePage(old_root.pages[0]), ShadowPage{1});

  auto restarted = MakeShadowPaging(storage);
  restarted->Begin();
  EXPECT_EQ(restarted->Read(0), ShadowPage{3});
  EXPECT_EQ(restarted->Read(1), ShadowPage{2});
}

TEST(ShadowPaging, AbortKeepsOldPage) {
  auto storage = std::make_shared<TestShadowStorage>(std::vector<ShadowPage>{{1}});
  auto database = MakeShadowPaging(storage);

  database->Begin();
  database->Write(0, ShadowPage{2});
  database->Abort();

  auto restarted = MakeShadowPaging(storage);
  restarted->Begin();
  EXPECT_EQ(restarted->Read(0), ShadowPage{1});
}

TEST(ShadowPaging, EmptyCommitEndsTransaction) {
  auto storage = std::make_shared<TestShadowStorage>(std::vector<ShadowPage>{{1}});
  auto database = MakeShadowPaging(storage);

  database->Begin();
  database->Commit();

  EXPECT_THROW(database->Commit(), std::runtime_error);
  EXPECT_EQ(storage->DurablePage(storage->DurableRoot().pages[0]), ShadowPage{1});
}

TEST(ShadowPaging, LastWriteWins) {
  auto storage = std::make_shared<TestShadowStorage>(std::vector<ShadowPage>{{1}});
  auto database = MakeShadowPaging(storage);

  database->Begin();
  database->Write(0, ShadowPage{2});
  database->Write(0, ShadowPage{3});
  EXPECT_EQ(database->Read(0), ShadowPage{3});
  database->Commit();

  auto restarted = MakeShadowPaging(storage);
  restarted->Begin();
  EXPECT_EQ(restarted->Read(0), ShadowPage{3});
}

TEST(ShadowPaging, SupportsSequentialTransactions) {
  auto storage = std::make_shared<TestShadowStorage>(std::vector<ShadowPage>{{1}, {10}});
  auto database = MakeShadowPaging(storage);

  database->Begin();
  database->Write(0, ShadowPage{2});
  database->Commit();

  database->Begin();
  EXPECT_EQ(database->Read(0), ShadowPage{2});
  database->Write(0, ShadowPage{3});
  database->Abort();

  database->Begin();
  EXPECT_EQ(database->Read(0), ShadowPage{2});
  database->Write(1, ShadowPage{11});
  database->Commit();

  auto restarted = MakeShadowPaging(storage);
  restarted->Begin();
  EXPECT_EQ(restarted->Read(0), ShadowPage{2});
  EXPECT_EQ(restarted->Read(1), ShadowPage{11});
}

TEST(ShadowPaging, CrashBeforeRootUpdateKeepsOldPages) {
  auto storage = std::make_shared<TestShadowStorage>(std::vector<ShadowPage>{{1}, {2}});
  storage->CrashAfterOperation(3);
  auto database = MakeShadowPaging(storage);

  database->Begin();
  database->Write(0, ShadowPage{3});
  database->Write(1, ShadowPage{4});
  EXPECT_THROW(database->Commit(), std::runtime_error);  // crash after Flush
  storage->Crash();

  auto restarted = MakeShadowPaging(storage);
  restarted->Begin();
  EXPECT_EQ(restarted->Read(0), ShadowPage{1});
  EXPECT_EQ(restarted->Read(1), ShadowPage{2});
}

TEST(ShadowPaging, CrashAfterRootUpdateKeepsNewPages) {
  auto storage = std::make_shared<TestShadowStorage>(std::vector<ShadowPage>{{1}, {2}});
  storage->CrashAfterOperation(4);
  auto database = MakeShadowPaging(storage);

  database->Begin();
  database->Write(0, ShadowPage{3});
  database->Write(1, ShadowPage{4});
  EXPECT_THROW(database->Commit(), std::runtime_error);  // crash after AtomicWriteRoot
  storage->Crash();

  auto restarted = MakeShadowPaging(storage);
  restarted->Begin();
  EXPECT_EQ(restarted->Read(0), ShadowPage{3});
  EXPECT_EQ(restarted->Read(1), ShadowPage{4});
}

}  // namespace
}  // namespace db
