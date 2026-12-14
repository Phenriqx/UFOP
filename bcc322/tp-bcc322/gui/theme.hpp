#ifndef GUI_THEME_HPP
#define GUI_THEME_HPP

#include <QFile>
#include <QString>

namespace gui::theme {
inline QString styleSheet() // aplica os tokens semanticos ao tema centralizado da interface
{
    QFile file(QStringLiteral(":/theme.qss"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    QString style = QString::fromUtf8(file.readAll());

    struct ThemeToken {
        const char* name;
        const char* color;
    };

    const ThemeToken tokens[] = {
        {"@background@", "#FAFAFA"},  {"@foreground@", "#18181B"},        {"@card@", "#FFFFFF"},
        {"@primary@", "#1B4536"},     {"@primaryForeground@", "#FFFFFF"}, {"@primaryHover@", "#28604C"},
        {"@muted@", "#F4F4F5"},       {"@mutedForeground@", "#52525B"},   {"@border@", "#D4D4D8"},
        {"@ring@", "#287452"},        {"@success@", "#166534"},           {"@successSurface@", "#F0FDF4"},
        {"@destructive@", "#991B1B"}, {"@errorSurface@", "#FEF2F2"}};

    for (const ThemeToken& token : tokens) {
        style.replace(QString::fromLatin1(token.name), QString::fromLatin1(token.color));
    }

    return style;
}
} // namespace gui::theme

#endif
