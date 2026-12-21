#include "base/json.h"
#include "base/parallel.h"
#include "graph/edit_document.h"
#include "graph/history.h"
#include "test_util.h"

using namespace lightspot;

TEST(json_roundtrip_and_canonical_order) {
  auto j = Json::parse(R"({"b":[1,2.5,-3e2,true,null],"a":{"z":"x","y":0.1},"s":"q\"\n\u00e9\ud83d\ude00"})");
  EXPECT(j.ok());
  const std::string out = j.value().dump();
  EXPECT_EQ(out, std::string(R"({"a":{"y":0.1,"z":"x"},"b":[1,2.5,-300,true,null],"s":"q\"\n)") + "\xC3\xA9\xF0\x9F\x98\x80\"}");
  auto again = Json::parse(out);
  EXPECT(again.ok() && again.value() == j.value());
  EXPECT(j.value()["a"]["y"].number() == 0.1);
  EXPECT(j.value()["missing"]["deeper"].isNull());
}

TEST(json_rejects_malformed_input) {
  for (const char* bad : {"", "{", "[1,]", "{\"a\":}", "01", "1.", "\"abc", "[1] x", "{\"a\" 1}", "\"\\x\"", "\"\\ud800\"", "nul", "-"}) {
    auto r = Json::parse(bad);
    if (r.ok()) std::printf("    accepted: %s\n", bad);
    EXPECT(!r.ok());
  }
}

TEST(json_limits_nesting_depth) {
  EXPECT(!Json::parse(std::string(100000, '[')).ok());
  std::string ok = std::string(60, '[') + std::string(60, ']');
  EXPECT(Json::parse(ok).ok());
}

TEST(json_number_formatting_roundtrips) {
  for (double d : {0.0, 1.0, -2.0, 0.7, 1.0 / 3.0, 1e-9, 123456789.125, 6500.0}) {
    auto back = Json::parse(Json(d).dump());
    EXPECT(back.ok() && back.value().number() == d);
  }
  EXPECT_EQ(Json(0.7).dump(), std::string("0.7"));
  EXPECT_EQ(Json(-0.0).dump(), std::string("0"));
}

TEST(edit_document_roundtrip_is_deterministic) {
  EditDocument d;
  d.source = {"asset-1", "content://x/1", ""};
  Operation o; o.id = "exposure-1"; o.type = "exposure"; o.params.set("ev", 0.7);
  d.operations.push_back(o);
  Operation u; u.id = "future-1"; u.type = "teleport"; u.version = 9; u.params.set("far", true);
  d.operations.push_back(u);

  const std::string text = d.serialize();
  auto back = EditDocument::parse(text);
  EXPECT(back.ok());
  EXPECT_EQ(back.value().serialize(), text);
  EXPECT_EQ(back.value().operations.size(), size_t(2));
  EXPECT(back.value().operations[1].params["far"].boolean());  // unknown op preserved
}

TEST(edit_document_validation) {
  EXPECT(!EditDocument::parse("[]").ok());
  EXPECT(!EditDocument::parse(R"({"operations":[]})").ok());                       // no schemaVersion
  EXPECT(!EditDocument::parse(R"({"schemaVersion":99,"operations":[]})").ok());   // from the future
  EXPECT(!EditDocument::parse(R"({"schemaVersion":1,"operations":[{"id":"a"}]})").ok());
  EXPECT(!EditDocument::parse(R"({"schemaVersion":1,"operations":[{"id":"a","type":"x"},{"id":"a","type":"y"}]})").ok());
  auto ok = EditDocument::parse(R"({"schemaVersion":1,"operations":[{"type":"exposure"}]})");
  EXPECT(ok.ok() && ok.value().operations[0].id == "exposure-1");
}

TEST(history_undo_redo_and_coalescing) {
  EditDocument d0;
  EditHistory h(d0);
  auto with = [](double ev) { EditDocument d; Operation o; o.id = "e"; o.type = "exposure"; o.params.set("ev", ev); d.operations.push_back(o); return d; };

  h.commit(with(0.1), "e");
  h.commit(with(0.2), "e");  // slider drag: merged
  h.commit(with(0.3), "e");
  EXPECT_EQ(h.size(), size_t(2));
  EXPECT_EQ(h.current().operations[0].params["ev"].number(), 0.3);
  EXPECT(h.undo());
  EXPECT(h.current().operations.empty());
  EXPECT(!h.undo());
  EXPECT(h.redo());
  EXPECT_EQ(h.current().operations[0].params["ev"].number(), 0.3);

  h.undo();
  h.commit(with(0.9), "e");  // new branch kills redo, and must not merge into old state
  EXPECT(!h.canRedo());
  EXPECT_EQ(h.size(), size_t(2));
  h.undo();
  EXPECT(h.current().operations.empty());
}

TEST(history_is_bounded) {
  EditHistory h(EditDocument{}, 5);
  for (int i = 0; i < 20; ++i) { EditDocument d; d.source.assetId = std::to_string(i); h.commit(d); }
  EXPECT_EQ(h.size(), size_t(5));
  EXPECT_EQ(h.current().source.assetId, std::string("19"));
  int undos = 0;
  while (h.undo()) ++undos;
  EXPECT_EQ(undos, 4);
}

TEST(parallel_rows_covers_every_row_once) {
  for (int rows : {1, 7, 100, 1000}) {
    std::vector<int> hits(rows, 0);
    parallelRows(rows, [&](int a, int b) { for (int i = a; i < b; ++i) hits[i]++; }, 4);
    bool all = true;
    for (int v : hits) all = all && v == 1;
    EXPECT(all);
  }
}
