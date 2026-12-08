#include "hal/prefs.hpp"

#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>

#include <algorithm>
#include <cstring>
#include <type_traits>

namespace HAL {

namespace {

using Adafruit_LittleFS_Namespace::File;
using Adafruit_LittleFS_Namespace::FILE_O_READ;
using Adafruit_LittleFS_Namespace::FILE_O_WRITE;

constexpr const char *PATH_ID              = "/p_id";
constexpr const char *PATH_KEY             = "/p_key";
constexpr const char *PATH_KNOWN_KEYS      = "/p_known";
constexpr const char *PATH_T_ACT_M         = "/p_tact";
constexpr const char *PATH_T_ECO_M         = "/p_teco";
constexpr const char *PATH_WIFI_SSID       = "/p_ssid";
constexpr const char *PATH_WIFI_PASS       = "/p_pass";
constexpr const char *PATH_PREV_TRANSITION = "/p_ptrans";
constexpr const char *PATH_PREV_MODE       = "/p_pmode";
constexpr const char *PATH_PREV_TIMES      = "/p_ptimes";
constexpr const char *PATH_RTC_OFFSET      = "/p_rtc";

// Mounted on first use, so a global Prefs object doesn't touch
// the filesystem before the core is initialized.
bool EnsureFs()
{
    static bool ready = false;
    if (!ready)
        ready = InternalFS.begin();
    return ready;
}

// Reads exactly `size` bytes. Fails if the file is missing or has another size.
// On a short read the buffer may be partially modified.
bool ReadBlob(const char *path, void *data, size_t size)
{
    if (!EnsureFs())
        return false;

    File file(InternalFS);
    if (!file.open(path, FILE_O_READ))
        return false;

    bool ok = file.size() == size &&
              file.read(data, size) == static_cast<int>(size);
    file.close();
    return ok;
}

// True if the file already holds exactly these bytes.
bool IsSame(const char *path, const uint8_t *data, size_t size)
{
    File file(InternalFS);
    if (!file.open(path, FILE_O_READ))
        return false;

    bool same = file.size() == size;
    uint8_t buf[32];
    for (size_t pos = 0; same && pos < size;) {
        size_t n = std::min(sizeof(buf), size - pos);
        same = file.read(buf, n) == static_cast<int>(n) &&
               std::memcmp(buf, data + pos, n) == 0;
        pos += n;
    }
    file.close();
    return same;
}

void WriteBlob(const char *path, const void *data, size_t size)
{
    if (!EnsureFs())
        return;

    const uint8_t *bytes = static_cast<const uint8_t *>(data);

    // Avoid needless flash wear
    if (IsSame(path, bytes, size))
        return;

    File file(InternalFS);
    if (!file.open(path, FILE_O_WRITE))
        return;

    // FILE_O_WRITE positions at the end, so rewind and overwrite.
    // Not removing the file first keeps the old value if power is lost.
    file.seek(0);
    if (file.write(bytes, size) == size)
        file.truncate();
    file.close();
}

template <typename T>
T Load(const char *path, const T &def)
{
    static_assert(std::is_trivially_copyable<T>::value,
                  "T needs explicit serialization");
    T val = def;
    if (!ReadBlob(path, &val, sizeof(T)))
        return def;
    return val;
}

template <typename T>
void Store(const char *path, const T &val)
{
    static_assert(std::is_trivially_copyable<T>::value,
                  "T needs explicit serialization");
    WriteBlob(path, &val, sizeof(T));
}

std::string LoadString(const char *path)
{
    if (!EnsureFs())
        return "";

    File file(InternalFS);
    if (!file.open(path, FILE_O_READ))
        return "";

    std::string val(file.size(), '\0');
    if (!val.empty() &&
        file.read(&val[0], val.size()) != static_cast<int>(val.size()))
        val.clear();
    file.close();
    return val;
}

} // namespace

Prefs::Prefs()
{
}

Prefs::~Prefs()
{
}

uint8_t Prefs::GetId()
{
    uint8_t def = ID_DEFAULT;
    return Load(PATH_ID, def);
}

void Prefs::PutId(uint8_t val)
{
    Store(PATH_ID, val);
}

void Prefs::GetKey(KeyT &val)
{
    val = Load(PATH_KEY, KeyT{});
}

void Prefs::PutKey(const KeyT &val)
{
    Store(PATH_KEY, val);
}

// Stored as the keys' bytes back to back; the count follows from the file size.
void Prefs::GetKnownKeys(KeysT &val)
{
    constexpr size_t KEY_SIZE = sizeof(KeysT::value_type);
    val.clear();

    if (!EnsureFs())
        return;

    File file(InternalFS);
    if (!file.open(PATH_KNOWN_KEYS, FILE_O_READ))
        return;

    size_t size = file.size();
    if (size > 0 && size % KEY_SIZE == 0) {
        val.resize(size / KEY_SIZE);
        if (file.read(val.data(), size) != static_cast<int>(size))
            val.clear();
    }
    file.close();
}

void Prefs::PutKnownKeys(const KeysT &val)
{
    static_assert(std::is_trivially_copyable<KeysT::value_type>::value,
                  "Known key type must be trivially copyable");
    WriteBlob(PATH_KNOWN_KEYS, val.data(),
              val.size() * sizeof(KeysT::value_type));
}

uint16_t Prefs::GetTActM()
{
    uint16_t def = T_ACT_M_DEFAULT;
    return Load(PATH_T_ACT_M, def);
}

void Prefs::PutTActM(uint16_t val)
{
    Store(PATH_T_ACT_M, val);
}

uint16_t Prefs::GetTEcoM()
{
    uint16_t def = T_ECO_M_DEFAULT;
    return Load(PATH_T_ECO_M, def);
}

void Prefs::PutTEcoM(uint16_t val)
{
    Store(PATH_T_ECO_M, val);
}

std::string Prefs::GetWifiSsid()
{
    return LoadString(PATH_WIFI_SSID);
}

void Prefs::PutWifiSsid(const std::string &val)
{
    WriteBlob(PATH_WIFI_SSID, val.data(), val.size());
}

std::string Prefs::GetWifiPass()
{
    return LoadString(PATH_WIFI_PASS);
}

void Prefs::PutWifiPass(const std::string &val)
{
    WriteBlob(PATH_WIFI_PASS, val.data(), val.size());
}

uint32_t Prefs::GetPrevTransition(uint32_t def)
{
    return Load(PATH_PREV_TRANSITION, def);
}

void Prefs::PutPrevTransition(uint32_t val)
{
    Store(PATH_PREV_TRANSITION, val);
}

uint8_t Prefs::GetPrevMode(uint8_t def)
{
    return Load(PATH_PREV_MODE, def);
}

void Prefs::PutPrevMode(uint8_t val)
{
    Store(PATH_PREV_MODE, val);
}

// Leaves `val` untouched if nothing is stored or the stored size differs.
void Prefs::GetPrevTimes(uint8_t *val, size_t size)
{
    if (!EnsureFs())
        return;

    File file(InternalFS);
    if (!file.open(PATH_PREV_TIMES, FILE_O_READ))
        return;

    if (file.size() == size)
        file.read(val, size);
    file.close();
}

void Prefs::PutPrevTimes(const uint8_t *val, size_t size)
{
    WriteBlob(PATH_PREV_TIMES, val, size);
}

uint32_t Prefs::GetRtcOffset(uint32_t def)
{
    return Load(PATH_RTC_OFFSET, def);
}

void Prefs::PutRtcOffset(uint32_t val)
{
    Store(PATH_RTC_OFFSET, val);
}

} // namespace HAL
