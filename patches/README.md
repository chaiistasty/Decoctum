# Qt 6.8.3 macOS accessibility ownership fix

`qt-6.8.3-cocoa-placeholder-ownership.patch` is a small source-level adaptation of the ownership correction in [Qt commit b1ed5f6](https://github.com/qt/qtbase/commit/b1ed5f656f064e553b33752f8e87d2f5b9553e38), associated with QTBUG-134784. It is not an unmodified cherry-pick.

A resolved placeholder table cell belongs to both its row array and the native accessibility cache. Qt 6.8.3 did not give the cache a separate reference. Destroying scanned dialogs could therefore leave an array holding an already released native object. This adaptation retains the cache's reference and invalidates a replaced cache owner after publishing the retained replacement, so notification reentry sees a valid cached object.

The patch preserves Qt 6.8.3's existing cache API and its `invalidate` ownership convention. It does not delete C++ accessibility interfaces, change the application ABI, or disable accessibility. Only the matching Cocoa platform plugin is rebuilt; Qt Core and Gui remain the official 6.8.3 binaries.

Source archive URL and SHA-256, patch digest, and upstream reference are recorded in `scripts/qt-cocoa-fix/provenance.json`. Original Qt source and licensing notices remain in the SSD toolchain's `src/qtbase-6.8.3` directory.

Apply with patch -p1 to Qt Base v6.8.3. Set QT_COCOA_SOURCE_DIR to its src/plugins/platforms/cocoa directory when configuring scripts/qt-cocoa-fix against the matching Qt SDK. Use libqcocoa.dylib inside Contents/PlugIns/platforms before signing the app.
