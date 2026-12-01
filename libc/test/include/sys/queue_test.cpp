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

TEST(LlvmLibcQueueTest, MacroLocalShadowing) {
  struct SEntry {
    int val;
    SLIST_ENTRY(SEntry) link;
  };
  SLIST_HEAD(SHead, SEntry);
  SHead s_init = SLIST_HEAD_INITIALIZER(s_init);
  SEntry s1 = {1, {nullptr}};
  SEntry s2 = {2, {nullptr}};
  SEntry s3 = {3, {nullptr}};
  SEntry s4 = {4, {nullptr}};
  SLIST_INSERT_HEAD(&s_init, &s3, link);
  SLIST_INSERT_HEAD(&s_init, &s2, link);
  SLIST_INSERT_HEAD(&s_init, &s1, link);
  {
    SEntry *cur = &s2;
    SLIST_REMOVE(&s_init, cur, SEntry, link);
    EXPECT_EQ(cur, &s2);
    EXPECT_EQ(SLIST_NEXT(&s1, link), &s3);
  }
  {
    SHead first = s_init;
    SHead last = SLIST_HEAD_INITIALIZER(last);
    SLIST_INSERT_HEAD(&last, &s4, link);
    SLIST_SWAP(&first, &last, SEntry);
    EXPECT_EQ(SLIST_FIRST(&first), &s4);
    EXPECT_EQ(SLIST_FIRST(&last), &s1);

    struct SHolder {
      SHead head;
    };
    SHolder h1 = {first};
    SHolder h2 = {last};
    SHolder *cur = &h1;
    SLIST_CONCAT(&cur->head, &h2.head, SEntry, link);
    EXPECT_EQ(cur, &h1);
    EXPECT_EQ(SLIST_FIRST(&h2.head), nullptr);
    EXPECT_EQ(SLIST_NEXT(&s4, link), &s1);
  }

  struct QEntry {
    int val;
    STAILQ_ENTRY(QEntry) link;
  };
  STAILQ_HEAD(QHead, QEntry);
  QHead first = STAILQ_HEAD_INITIALIZER(first);
  QEntry q1 = {1, {nullptr}};
  QEntry q2 = {2, {nullptr}};
  QEntry q3 = {3, {nullptr}};
  QEntry q4 = {4, {nullptr}};
  STAILQ_INSERT_TAIL(&first, &q1, link);
  STAILQ_INSERT_TAIL(&first, &q2, link);
  STAILQ_INSERT_TAIL(&first, &q3, link);
  {
    QEntry *cur = &q2;
    STAILQ_REMOVE(&first, cur, QEntry, link);
    EXPECT_EQ(cur, &q2);
    EXPECT_EQ(STAILQ_NEXT(&q1, link), &q3);
    EXPECT_EQ(STAILQ_LAST(&first, QEntry, link), &q3);
  }
  QHead last = STAILQ_HEAD_INITIALIZER(last);
  STAILQ_INSERT_TAIL(&last, &q4, link);
  STAILQ_SWAP(&first, &last, QEntry);
  EXPECT_EQ(STAILQ_FIRST(&first), &q4);
  EXPECT_EQ(STAILQ_LAST(&first, QEntry, link), &q4);
  EXPECT_EQ(STAILQ_FIRST(&last), &q1);
  EXPECT_EQ(STAILQ_LAST(&last, QEntry, link), &q3);
}

} // namespace LIBC_NAMESPACE_DECL
