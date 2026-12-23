# The reconnection as it was before nasa/fprime#4136, and the assertion that #3973 removed
git checkout 40142d7d396 -- Drv/Ip/SocketComponentHelper.cpp Drv/Ip/SocketComponentHelper.hpp
git apply - <<'PATCH'
--- a/Drv/Ip/IpSocket.cpp
+++ b/Drv/Ip/IpSocket.cpp
@@ -138,3 +138,4 @@
 SocketIpStatus IpSocket::send(const SocketDescriptor& socketDescriptor, const U8* const data, const FwSizeType size) {
+    FW_ASSERT(socketDescriptor.fd != -1, static_cast<FwAssertArgType>(socketDescriptor.fd));
     FW_ASSERT((size == 0) || (data != nullptr));
     // Zero-size sends are a no-op
PATCH
