package android.os;
public final class Build {
  private static String property(String name, String fallback) {
    return System.getProperty("venture.device." + name, fallback);
  }
  private static long longProperty(String name, long fallback) {
    try {
      return Long.parseLong(property(name, Long.toString(fallback)));
    } catch (NumberFormatException e) {
      return fallback;
    }
  }
  public static final String UNKNOWN = "unknown", SOC_MODEL = UNKNOWN, SOC_MANUFACTURER = UNKNOWN;
  // Android 12 hardware SKUs: "unknown" when the device sets no ro.boot.hardware.sku.
  public static final String SKU = UNKNOWN, ODM_SKU = UNKNOWN;
  // The native launch-time identity is installed before this class initializes.
  // These are not compile-time constants: callers must observe the selected APK profile
  // and the player's Spoof settings.
  public static final String MANUFACTURER = property("manufacturer", "Oculus");
  public static final String MODEL = property("model", UNKNOWN);
  public static final String DEVICE = property("name", UNKNOWN);
  public static final String BRAND = property("brand", "oculus");
  public static final String PRODUCT = property("product", DEVICE);
  public static final String HARDWARE = property("hardware", DEVICE);
  public static final String BOARD = property("board", DEVICE);
  public static final String TYPE = property("type", "user");
  public static final String TAGS = property("tags", "release-keys");
  public static final String USER = property("user", UNKNOWN);
  public static final String ID = property("id", "Venture");
  public static final String DISPLAY = property("display", ID);
  public static final String HOST = property("host", "venture");
  public static final String FINGERPRINT = property("fingerprint",
      "oculus/" + DEVICE + "/" + DEVICE + ":12/Venture/0:user/release-keys");
  public static final String CPU_ABI = System.getProperty("venture.guest.abi", "arm64-v8a"), CPU_ABI2 = "";
  public static final String SERIAL = property("serial", UNKNOWN);
  // The build time in milliseconds since the epoch (ro.build.date.utc * 1000).
  public static final long TIME = longProperty("time", 1646092800000L);
  public static final String[] SUPPORTED_ABIS = {CPU_ABI},
                               SUPPORTED_64_BIT_ABIS = CPU_ABI.equals("arm64-v8a") ? new String[] {CPU_ABI} : new String[] {},
                               SUPPORTED_32_BIT_ABIS = CPU_ABI.equals("armeabi-v7a") ? new String[] {CPU_ABI} : new String[] {};
  public static class VERSION {
    public static int SDK_INT = 32;
    public static final int PREVIEW_SDK_INT = 0;
    public static String SDK = "32";
    public static final String RELEASE = property("release", "12"),
                               CODENAME = property("codename", "REL"),
                               INCREMENTAL = property("incremental", "1");
    // ro.build.version.security_patch is not set: AOSP reads it as "".
    public static final String SECURITY_PATCH = "", BASE_OS = "";
  }
  public static class VERSION_CODES {
    public static final int LOLLIPOP = 21, M = 23, N = 24, N_MR1 = 25, O = 26, O_MR1 = 27, P = 28,
                            Q = 29, R = 30, S = 31, S_V2 = 32, TIRAMISU = 33;
  }
}
