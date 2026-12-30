# Add project specific ProGuard rules here.
# By default, the flags in this file are appended to flags specified
# in C:\tools\adt-bundle-windows-x86_64-20131030\sdk/tools/proguard/proguard-android.txt
# You can edit the include path and order by changing the proguardFiles
# directive in build.gradle.
#
# For more details, see
#   http://developer.android.com/guide/developing/tools/proguard.html

# Add any project specific keep options here:

# If your project uses WebView with JS, uncomment the following
# and specify the fully qualified class name to the JavaScript interface
# class:
#-keepclassmembers class fqcn.of.javascript.interface.for.webview {
#   public *;
#}

# Native callbacks are looked up by name from the prebuilt ARM64 runtime.
-keepclasseswithmembers,includedescriptorclasses class com.winlator.cmod.** {
    native <methods>;
}
-keepclassmembers class com.winlator.cmod.** {
    void setStride(short);
    void handleNewConnection(int);
    void handleExistingConnection(int);
    void addAncillaryFd(int);
    void killConnection(int);
    long getSharedEGLContext();
    void flushFrontbuffer(int,int);
}
-keepclassmembers class com.winlator.cmod.container.Shortcut { java.io.File file; }
-keep class com.github.luben.zstd.** { *; }
-keepattributes Signature,InnerClasses,EnclosingMethod,*Annotation*

# Optional OkHttp Bouncy Castle adapter and Conscrypt's legacy Android sockets.
# No BCJSSE provider is bundled, and the minimum Android version is API 26.
-dontwarn com.android.org.conscrypt.SSLParametersImpl
-dontwarn org.apache.harmony.xnet.provider.jsse.SSLParametersImpl
-dontwarn org.bouncycastle.jsse.BCSSLParameters
-dontwarn org.bouncycastle.jsse.BCSSLSocket
-dontwarn org.bouncycastle.jsse.provider.BouncyCastleJsseProvider

# Keep warnings and errors. Eliminate per-frame debug and informational messages.
-assumenosideeffects class android.util.Log {
    public static int v(...);
    public static int d(...);
    public static int i(...);
}
