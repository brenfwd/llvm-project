//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Unittests for sys/queue.h macros.
///
//===----------------------------------------------------------------------===//

#include "src/__support/CPP/string.h"
#include "src/__support/char_vector.h"
#include "src/__support/macros/config.h"
#include "test/UnitTest/Test.h"

#include "include/llvm-libc-macros/sys-queue-macros.h"

using LIBC_NAMESPACE::CharVector;
using LIBC_NAMESPACE::cpp::string;

namespace LIBC_NAMESPACE_DECL {

TEST(LlvmLibcQueueTest, SList) {
  struct Entry {
    char c;
    SLIST_ENTRY(Entry) entries;
  };

  SLIST_HEAD(Head, Entry);

  Head head = SLIST_HEAD_INITIALIZER(head);

  struct Contains : public testing::Matcher<Head> {
    string s;
    Contains(string s) : s(s) {}
    bool match(Head head) {
      Entry *e;
      CharVector v;
      SLIST_FOREACH(e, &head, entries) { v.append(e->c); }
      return s == v.c_str();
    }
  };

  Entry e1 = {'a', {NULL}};
  SLIST_INSERT_HEAD(&head, &e1, entries);

  ASSERT_THAT(head, Contains("a"));

  Entry e2 = {'b', {NULL}};
  SLIST_INSERT_AFTER(&e1, &e2, entries);

  ASSERT_THAT(head, Contains("ab"));

  Head head2 = SLIST_HEAD_INITIALIZER(head);

  Entry e3 = {'c', {NULL}};
  SLIST_INSERT_HEAD(&head2, &e3, entries);

  ASSERT_THAT(head2, Contains("c"));

  SLIST_SWAP(&head, &head2, Entry);

  ASSERT_THAT(head2, Contains("ab"));

  SLIST_CONCAT(&head2, &head, Entry, entries);

  ASSERT_THAT(head2, Contains("abc"));

  SLIST_CONCAT(&head, &head2, Entry, entries);

  ASSERT_THAT(head, Contains("abc"));

  Entry *e = NULL, *tmp = NULL;
  SLIST_FOREACH_SAFE(e, &head, entries, tmp) {
    if (e == &e2) {
      SLIST_REMOVE(&head, e, Entry, entries);
    }
  }

  ASSERT_THAT(head, Contains("ac"));

  while (!SLIST_EMPTY(&head)) {
    e = SLIST_FIRST(&head);
    SLIST_REMOVE_HEAD(&head, entries);
  }

  ASSERT_TRUE(SLIST_EMPTY(&head));
}

TEST(LlvmLibcQueueTest, ForeachFromIfElse) {
  struct SEntry {
    int val;
    SLIST_ENTRY(SEntry) link;
  };
  SLIST_HEAD(SHead, SEntry);
  SHead sh = SLIST_HEAD_INITIALIZER(sh);
  SEntry s1 = {1, {nullptr}};
  SEntry s2 = {2, {nullptr}};
  SEntry s3 = {3, {nullptr}};
  SLIST_INSERT_HEAD(&sh, &s3, link);
  SLIST_INSERT_HEAD(&sh, &s2, link);
  SLIST_INSERT_HEAD(&sh, &s1, link);

  int sum = 0;
  int elses = 0;
  SEntry *sit = &s1;
  SEntry *stmp = nullptr;
  if (false)
    SLIST_FOREACH_FROM(sit, &sh, link) { sum += sit->val; }
  if (false)
    SLIST_FOREACH_FROM_SAFE(sit, &sh, link, stmp) { sum += sit->val; }
  EXPECT_EQ(sum, 0);
  EXPECT_EQ(sit, &s1);
  if (false)
    SLIST_FOREACH_FROM(sit, &sh, link) { sum += sit->val; }
  else
    ++elses;
  if (false)
    SLIST_FOREACH_FROM_SAFE(sit, &sh, link, stmp) { sum += sit->val; }
  else
    ++elses;
  EXPECT_EQ(sum, 0);
  EXPECT_EQ(elses, 2);

  sit = &s2;
  SLIST_FOREACH_FROM(sit, &sh, link) { sum += sit->val; }
  EXPECT_EQ(sum, 5);
  EXPECT_EQ(sit, nullptr);

  SLIST_FOREACH_FROM(sit, &sh, link) { sum += sit->val; }
  EXPECT_EQ(sum, 11);

  sit = &s2;
  SLIST_FOREACH_FROM_SAFE(sit, &sh, link, stmp) {
    if (sit == &s2)
      SLIST_REMOVE(&sh, sit, SEntry, link);
    sum += sit->val;
  }
  EXPECT_EQ(sum, 16);
  EXPECT_EQ(sit, nullptr);
  EXPECT_EQ(SLIST_NEXT(&s1, link), &s3);

  SLIST_FOREACH_FROM_SAFE(sit, &sh, link, stmp) { sum += sit->val; }
  EXPECT_EQ(sum, 20);

  struct QEntry {
    int val;
    STAILQ_ENTRY(QEntry) link;
  };
  STAILQ_HEAD(QHead, QEntry);
  QHead qh = STAILQ_HEAD_INITIALIZER(qh);
  QEntry q1 = {10, {nullptr}};
  QEntry q2 = {20, {nullptr}};
  QEntry q3 = {30, {nullptr}};
  STAILQ_INSERT_TAIL(&qh, &q1, link);
  STAILQ_INSERT_TAIL(&qh, &q2, link);
  STAILQ_INSERT_TAIL(&qh, &q3, link);

  int qsum = 0;
  QEntry *qit = &q1;
  QEntry *qtmp = nullptr;
  if (false)
    STAILQ_FOREACH_FROM(qit, &qh, link) { qsum += qit->val; }
  if (false)
    STAILQ_FOREACH_FROM_SAFE(qit, &qh, link, qtmp) { qsum += qit->val; }
  EXPECT_EQ(qsum, 0);
  EXPECT_EQ(qit, &q1);
  if (false)
    STAILQ_FOREACH_FROM(qit, &qh, link) { qsum += qit->val; }
  else
    ++elses;
  if (false)
    STAILQ_FOREACH_FROM_SAFE(qit, &qh, link, qtmp) { qsum += qit->val; }
  else
    ++elses;
  EXPECT_EQ(qsum, 0);
  EXPECT_EQ(elses, 4);

  qit = &q2;
  STAILQ_FOREACH_FROM(qit, &qh, link) { qsum += qit->val; }
  EXPECT_EQ(qsum, 50);
  EXPECT_EQ(qit, nullptr);

  STAILQ_FOREACH_FROM(qit, &qh, link) { qsum += qit->val; }
  EXPECT_EQ(qsum, 110);

  qit = &q2;
  STAILQ_FOREACH_FROM_SAFE(qit, &qh, link, qtmp) {
    if (qit == &q2)
      STAILQ_REMOVE(&qh, qit, QEntry, link);
    qsum += qit->val;
  }
  EXPECT_EQ(qsum, 160);
  EXPECT_EQ(qit, nullptr);
  EXPECT_EQ(STAILQ_NEXT(&q1, link), &q3);

  STAILQ_FOREACH_FROM_SAFE(qit, &qh, link, qtmp) { qsum += qit->val; }
  EXPECT_EQ(qsum, 200);
}

TEST(LlvmLibcQueueTest, STailQ) {
  struct Entry {
    char c;
    STAILQ_ENTRY(Entry) entries;
  };

  STAILQ_HEAD(Head, Entry);

  Head head = STAILQ_HEAD_INITIALIZER(head);

  struct Contains : public testing::Matcher<Head> {
    string s;
    Contains(string s) : s(s) {}
    bool match(Head head) {
      Entry *e;
      CharVector v;
      STAILQ_FOREACH(e, &head, entries) { v.append(e->c); }
      return s == v.c_str();
    }
  };

  STAILQ_INIT(&head);
  ASSERT_TRUE(STAILQ_EMPTY(&head));

  Entry e1 = {'a', {NULL}};
  STAILQ_INSERT_HEAD(&head, &e1, entries);

  ASSERT_THAT(head, Contains("a"));

  Entry e2 = {'b', {NULL}};
  STAILQ_INSERT_TAIL(&head, &e2, entries);

  ASSERT_THAT(head, Contains("ab"));

  Entry e3 = {'c', {NULL}};
  STAILQ_INSERT_AFTER(&head, &e2, &e3, entries);

  ASSERT_THAT(head, Contains("abc"));

  Head head2 = STAILQ_HEAD_INITIALIZER(head);

  Entry e4 = {'d', {NULL}};
  STAILQ_INSERT_HEAD(&head2, &e4, entries);

  ASSERT_THAT(head2, Contains("d"));

  STAILQ_SWAP(&head, &head2, Entry);

  ASSERT_THAT(head2, Contains("abc"));

  STAILQ_CONCAT(&head2, &head, Entry, entries);

  ASSERT_EQ(STAILQ_FIRST(&head2), &e1);
  ASSERT_EQ(STAILQ_LAST(&head2, Entry, entries), &e4);

  ASSERT_THAT(head2, Contains("abcd"));

  STAILQ_CONCAT(&head, &head2, Entry, entries);

  ASSERT_EQ(STAILQ_FIRST(&head), &e1);
  ASSERT_EQ(STAILQ_LAST(&head, Entry, entries), &e4);

  ASSERT_THAT(head, Contains("abcd"));

  Entry *e = NULL, *tmp = NULL;
  STAILQ_FOREACH_SAFE(e, &head, entries, tmp) {
    if (e == &e2) {
      STAILQ_REMOVE(&head, e, Entry, entries);
    }
  }

  ASSERT_THAT(head, Contains("acd"));

  while (!STAILQ_EMPTY(&head)) {
    e = STAILQ_FIRST(&head);
    STAILQ_REMOVE_HEAD(&head, entries);
  }

  ASSERT_TRUE(STAILQ_EMPTY(&head));
}

} // namespace LIBC_NAMESPACE_DECL
