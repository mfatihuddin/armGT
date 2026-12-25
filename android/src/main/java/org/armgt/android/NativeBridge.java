package org.armgt.android;

/**
 * Owns the native armGT command/memory bridge.
 *
 * The current Android native target runs the existing RendererBridge in headless mode.
 * It does not yet provide a Vulkan renderer or a complete game launcher.
 */
public final class NativeBridge implements AutoCloseable {
    static {
        System.loadLibrary("armgt_android");
    }

    private long nativeHandle;

    public NativeBridge() {
        nativeHandle = nativeCreate();
        if (nativeHandle == 0) {
            throw new IllegalStateException("Unable to create armGT native runtime");
        }
    }

    /**
     * Starts the native shared-memory command bridge.
     *
     * @param sharedMemoryPath app-private file path used for the shared command session
     * @return true when the native bridge and worker thread start successfully
     */
    public synchronized boolean start(String sharedMemoryPath) {
        if (nativeHandle == 0 || sharedMemoryPath == null || sharedMemoryPath.isEmpty()) {
            return false;
        }
        return nativeStart(nativeHandle, sharedMemoryPath);
    }

    public synchronized boolean isRunning() {
        return nativeHandle != 0 && nativeIsRunning(nativeHandle);
    }

    @Override
    public synchronized void close() {
        if (nativeHandle == 0) {
            return;
        }
        nativeStop(nativeHandle);
        nativeDestroy(nativeHandle);
        nativeHandle = 0;
    }

    private static native long nativeCreate();
    private static native boolean nativeStart(long handle, String sharedMemoryPath);
    private static native void nativeStop(long handle);
    private static native boolean nativeIsRunning(long handle);
    private static native void nativeDestroy(long handle);
}
