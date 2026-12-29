// SPDX-License-Identifier: GPL-3.0-only
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 3)
        return 2;
    QSvgRenderer svg(QString::fromLocal8Bit(argv[1]));
    if (!svg.isValid())
        return 1;
    QDir output(QString::fromLocal8Bit(argv[2]));
    output.mkpath(".");
    for (const auto size : { 16, 32, 64, 128, 256, 512, 1024 }) {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        svg.render(&painter);
        painter.end();
        if (!image.save(output.filePath(QString::number(size) + ".png")))
            return 1;
    }
    return 0;
}
