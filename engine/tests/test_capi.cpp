#include "capi/lightspot_engine.h"
#include "test_util.h"

using namespace testutil;

static ls_image* makeImage(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
  std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
  for (size_t i = 0; i < px.size(); i += 4) { px[i] = r; px[i + 1] = g; px[i + 2] = b; px[i + 3] = 255; }
  ls_image* img = nullptr;
  EXPECT_EQ(ls_image_from_rgba8(px.data(), w, h, w * 4, &img), LS_OK);
  return img;
}

TEST(capi_render_roundtrip) {
  ls_engine* e = ls_engine_create(0);
  ls_image* src = makeImage(40, 30, 128, 128, 128);
  const char* json = R"({"schemaVersion":1,"operations":[
      {"id":"e","type":"exposure","parameters":{"ev":1}},
      {"id":"x","type":"hologram","parameters":{}}]})";

  ls_image* out = nullptr;
  char* warnings = nullptr;
  EXPECT_EQ(ls_render(e, src, json, 20, 1, nullptr, &out, &warnings), LS_OK);
  EXPECT_EQ(ls_image_width(out), 20);
  EXPECT_EQ(ls_image_height(out), 15);
  EXPECT(warnings && std::strstr(warnings, "hologram"));
  ls_buffer_free(reinterpret_cast<uint8_t*>(warnings));

  std::vector<uint8_t> px(20 * 15 * 4);
  EXPECT_EQ(ls_image_copy_rgba8(out, px.data(), 20 * 4), LS_OK);
  // sRGB 128 doubled in linear light (one stop) is sRGB ~ 174.
  EXPECT_NEAR(px[0], 174, 2);
  EXPECT_EQ(int(px[3]), 255);

  uint32_t hist[1024];
  EXPECT_EQ(ls_image_histogram(out, hist), LS_OK);
  EXPECT_EQ(hist[px[0]], 300u);

  ls_image_release(out); ls_image_release(src); ls_engine_destroy(e);
}

TEST(capi_errors_are_reported_not_thrown) {
  ls_engine* e = ls_engine_create(1 << 20);
  ls_image* src = makeImage(4, 4, 1, 2, 3);
  ls_image* out = nullptr;
  EXPECT_EQ(ls_render(e, src, "{not json", 0, 1, nullptr, &out, nullptr), LS_ERR_PARSE);
  EXPECT(std::strlen(ls_last_error()) > 0);
  EXPECT(out == nullptr);
  EXPECT_EQ(ls_render(e, src, R"({"schemaVersion":1,"operations":[{"id":"a","type":"crop","parameters":5}]})", 0, 1, nullptr, &out, nullptr), LS_ERR_PARSE);
  EXPECT_EQ(ls_render(nullptr, src, "{}", 0, 1, nullptr, &out, nullptr), LS_ERR_INVALID_ARGUMENT);
  EXPECT_EQ(ls_image_from_rgba8(nullptr, 4, 4, 16, &out), LS_ERR_INVALID_ARGUMENT);
  uint8_t tiny[4] = {};
  EXPECT_EQ(ls_image_from_rgba8(tiny, 100000, 100000, 400000, &out), LS_ERR_INVALID_ARGUMENT);
  EXPECT_EQ(ls_image_decode(reinterpret_cast<const uint8_t*>("junk"), 4, &out), LS_ERR_UNSUPPORTED_FORMAT);
  ls_image_release(nullptr); ls_cancel_release(nullptr); ls_engine_destroy(nullptr);  // no-ops
  ls_image_release(src); ls_engine_destroy(e);
}

TEST(capi_cancellation_and_export_encode) {
  ls_engine* e = ls_engine_create(0);
  ls_image* src = makeImage(16, 16, 10, 20, 30);
  ls_cancel* c = ls_cancel_create();
  ls_cancel_trigger(c);
  ls_image* out = nullptr;
  EXPECT_EQ(ls_render(e, src, R"({"schemaVersion":1,"operations":[]})", 0, 1, c, &out, nullptr), LS_ERR_CANCELLED);
  ls_cancel_release(c);

  EXPECT_EQ(ls_render(e, src, R"({"schemaVersion":1,"operations":[]})", 0, 0, nullptr, &out, nullptr), LS_OK);
  uint8_t* data = nullptr; size_t size = 0;
  EXPECT_EQ(ls_image_encode(out, LS_FORMAT_PPM, 90, &data, &size), LS_OK);
  EXPECT(size > 16 * 16 * 3);
  ls_image* back = nullptr;
  EXPECT_EQ(ls_image_decode(data, size, &back), LS_OK);
  EXPECT_EQ(ls_image_width(back), 16);
  ls_buffer_free(data);
  ls_image_release(back); ls_image_release(out); ls_image_release(src); ls_engine_destroy(e);
}
