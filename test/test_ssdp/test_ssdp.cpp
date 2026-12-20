// Tests for lib/SsdpProtocol. They run on the computer: pio test -e native
#include <SsdpProtocol.h>
#include <string.h>
#include <unity.h>

void setUp() {}
void tearDown() {}

// Made-up values: a locally administered MAC and an address from the documentation range
static const uint8_t kMac[6] = {0x02, 0x00, 0x00, 0xaa, 0xbb, 0xcc};
static const uint8_t kIp[4] = {192, 0, 2, 10};

static ssdp::Device device() {
  ssdp::Device d = {"38323636-4558-4dda-9188-cda0e600ccbb",
                    "upnp:rootdevice",
                    "bridge1",
                    "http://192.0.2.10/index.html",
                    "02:00:00:AA:BB:CC",
                    "ESP32",
                    "abc1234",
                    "https://example.com/model",
                    "Maker",
                    "https://example.com/",
                    "Arduino/1.0",
                    "description.xml",
                    80};
  return d;
}

static bool parse(const char* packet, ssdp::Search& search) {
  return ssdp::parseSearch(packet, strlen(packet), "upnp:rootdevice", search);
}

static void test_uuid() {
  char uuid[40];
  ssdp::formatUuid(uuid, sizeof(uuid), kMac);
  TEST_ASSERT_EQUAL_STRING("38323636-4558-4dda-9188-cda0e600ccbb", uuid);
}

static void test_search_for_all() {
  ssdp::Search search;
  TEST_ASSERT_TRUE(parse("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\n"
                         "MX: 3\r\nST: ssdp:all\r\n\r\n",
                         search));
  TEST_ASSERT_EQUAL_STRING("ssdp:all", search.target);
  TEST_ASSERT_EQUAL_STRING("::upnp:rootdevice", search.usnSuffix);
  TEST_ASSERT_EQUAL(3, search.mxSeconds);
}

static void test_search_for_root_device_and_type() {
  ssdp::Search search;
  TEST_ASSERT_TRUE(parse("M-SEARCH * HTTP/1.1\r\nST: upnp:rootdevice\r\n\r\n", search));
  TEST_ASSERT_EQUAL_STRING("upnp:rootdevice", search.target);
  TEST_ASSERT_EQUAL_STRING("::upnp:rootdevice", search.usnSuffix);
  TEST_ASSERT_EQUAL(0, search.mxSeconds);  // no MX

  // The device type, ignoring case
  const char* typeSearch = "M-SEARCH * HTTP/1.1\r\nST: urn:Example:Bridge\r\n\r\n";
  TEST_ASSERT_TRUE(ssdp::parseSearch(typeSearch, strlen(typeSearch), "urn:example:bridge", search));
  TEST_ASSERT_EQUAL_STRING("::urn:example:bridge", search.usnSuffix);
}

static void test_search_lenient_format() {
  ssdp::Search search;
  // Lower-case header names, LF line endings, spaces around the value
  TEST_ASSERT_TRUE(parse("M-SEARCH * HTTP/1.1\nst:   ssdp:all  \nmx:5\n\n", search));
  TEST_ASSERT_EQUAL_STRING("ssdp:all", search.target);
  TEST_ASSERT_EQUAL(5, search.mxSeconds);
}

static void test_search_not_answered() {
  ssdp::Search search;
  TEST_ASSERT_FALSE(parse("M-SEARCH * HTTP/1.1\r\nST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n", search));
  TEST_ASSERT_FALSE(parse("M-SEARCH * HTTP/1.1\r\nMX: 3\r\n\r\n", search));                // no ST
  TEST_ASSERT_FALSE(parse("NOTIFY * HTTP/1.1\r\nNT: upnp:rootdevice\r\n\r\n", search));     // not a search
  TEST_ASSERT_FALSE(parse("M-SEARCH /x HTTP/1.1\r\nST: ssdp:all\r\n\r\n", search));         // URI isn't *
  TEST_ASSERT_FALSE(parse("M-SEARCH * HTTP/1.1\r\n\r\nST: ssdp:all\r\n\r\n", search));      // ST after the headers
  TEST_ASSERT_FALSE(parse("M-SEARCH", search));
  TEST_ASSERT_FALSE(parse("M-SEARCH * HTTP/1.1\r\nST: ssdp:allxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
                          "xxxxxxxxxxxxxxxxxxxxxxxx\r\n\r\n",
                          search));  // too long to be ours
}

static void test_reply_delay() {
  TEST_ASSERT_EQUAL(0, ssdp::replyDelayMs(0, 12345));
  TEST_ASSERT_EQUAL(2000, ssdp::replyDelayMs(3, 5000));
  TEST_ASSERT_EQUAL(5000, ssdp::replyDelayMs(60, 25000));             // at most kMaxReplyDelayMs
  TEST_ASSERT_TRUE(ssdp::replyDelayMs(0xFFFFFFFF, 0xFFFFFFFF) < ssdp::kMaxReplyDelayMs);  // no overflow
}

static void test_search_reply() {
  ssdp::Search search;
  TEST_ASSERT_TRUE(parse("M-SEARCH * HTTP/1.1\r\nST: ssdp:all\r\n\r\n", search));
  char out[512];
  size_t length = ssdp::formatSearchReply(out, sizeof(out), device(), search, kIp);
  TEST_ASSERT_EQUAL_STRING(
      "HTTP/1.1 200 OK\r\n"
      "EXT:\r\n"
      "CACHE-CONTROL: max-age=1200\r\n"
      "SERVER: Arduino/1.0 UPNP/1.1 ESP32/abc1234\r\n"
      "USN: uuid:38323636-4558-4dda-9188-cda0e600ccbb::upnp:rootdevice\r\n"
      "ST: ssdp:all\r\n"
      "LOCATION: http://192.0.2.10:80/description.xml\r\n"
      "\r\n",
      out);
  TEST_ASSERT_EQUAL(strlen(out), length);
}

static void test_alive() {
  char out[512];
  TEST_ASSERT_TRUE(ssdp::formatAlive(out, sizeof(out), device(), kIp) > 0);
  TEST_ASSERT_EQUAL_STRING(
      "NOTIFY * HTTP/1.1\r\n"
      "HOST: 239.255.255.250:1900\r\n"
      "NTS: ssdp:alive\r\n"
      "CACHE-CONTROL: max-age=1200\r\n"
      "SERVER: Arduino/1.0 UPNP/1.1 ESP32/abc1234\r\n"
      "USN: uuid:38323636-4558-4dda-9188-cda0e600ccbb::upnp:rootdevice\r\n"
      "NT: upnp:rootdevice\r\n"
      "LOCATION: http://192.0.2.10:80/description.xml\r\n"
      "\r\n",
      out);
}

static void test_description() {
  char out[1536];
  TEST_ASSERT_TRUE(ssdp::formatDescription(out, sizeof(out), device(), kIp) > 0);
  TEST_ASSERT_EQUAL_STRING(
      "<?xml version=\"1.0\"?>"
      "<root xmlns=\"urn:schemas-upnp-org:device-1-0\">"
      "<specVersion><major>1</major><minor>0</minor></specVersion>"
      "<URLBase>http://192.0.2.10:80/</URLBase>"
      "<device>"
      "<deviceType>urn:schemas-upnp-org:device:upnp:rootdevice:1</deviceType>"
      "<friendlyName>bridge1</friendlyName>"
      "<presentationURL>http://192.0.2.10/index.html</presentationURL>"
      "<serialNumber>02:00:00:AA:BB:CC</serialNumber>"
      "<modelName>ESP32</modelName>"
      "<modelDescription></modelDescription>"
      "<modelNumber>abc1234</modelNumber>"
      "<modelURL>https://example.com/model</modelURL>"
      "<manufacturer>Maker</manufacturer>"
      "<manufacturerURL>https://example.com/</manufacturerURL>"
      "<UDN>uuid:38323636-4558-4dda-9188-cda0e600ccbb</UDN>"
      "<serviceList></serviceList>"
      "<iconList></iconList>"
      "</device>"
      "</root>\r\n"
      "\r\n",
      out);
}

static void test_too_small_buffer() {
  char out[64];
  TEST_ASSERT_EQUAL(0, ssdp::formatAlive(out, sizeof(out), device(), kIp));
  TEST_ASSERT_EQUAL_STRING("", out);
  TEST_ASSERT_EQUAL(0, ssdp::formatDescription(out, sizeof(out), device(), kIp));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_uuid);
  RUN_TEST(test_search_for_all);
  RUN_TEST(test_search_for_root_device_and_type);
  RUN_TEST(test_search_lenient_format);
  RUN_TEST(test_search_not_answered);
  RUN_TEST(test_reply_delay);
  RUN_TEST(test_search_reply);
  RUN_TEST(test_alive);
  RUN_TEST(test_description);
  RUN_TEST(test_too_small_buffer);
  return UNITY_END();
}
