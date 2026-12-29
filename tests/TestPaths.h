// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QDir>

// macOS Qt may ignore TMPDIR for its default temporary directory. Honor it explicitly.
inline QString testTemporaryPath()
{
    auto root = qEnvironmentVariable("DECOCTUM_TEST_TMPDIR");
    if (root.isEmpty())
        root = qEnvironmentVariable("TMPDIR");
    if (root.isEmpty())
        root = QDir::tempPath();
    return QDir(root).filePath("decoctum-test-XXXXXX");
}
