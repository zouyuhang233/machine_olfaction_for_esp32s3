#include "ModernCombo.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QListView>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QWidget>

namespace {

bool g_dark = false;
constexpr const char *kInstalledProp = "modernComboInstalled";

QString viewStyleSheet(bool dark)
{
    if (dark) {
        return QStringLiteral(
            "QAbstractItemView {"
            "  background-color: #16181D;"
            "  border: 1px solid #2E323B;"
            "  border-radius: 12px;"
            "  padding: 5px;"
            "  outline: none;"
            "  color: #F4F4F5;"
            "}"
            "QAbstractItemView::item {"
            "  border: none;"
            "  background: transparent;"
            "  min-height: 34px;"
            "  padding: 0px;"
            "}"
            "QScrollBar:vertical {"
            "  background: transparent;"
            "  width: 6px;"
            "  margin: 4px 2px 4px 0px;"
            "}"
            "QScrollBar::handle:vertical {"
            "  background: rgba(255,255,255,0.18);"
            "  border-radius: 3px;"
            "  min-height: 24px;"
            "}"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
            "  background: transparent; height: 0px;"
            "}");
    }
    return QStringLiteral(
        "QAbstractItemView {"
        "  background-color: #FFFFFF;"
        "  border: 1px solid #E4E4E7;"
        "  border-radius: 12px;"
        "  padding: 5px;"
        "  outline: none;"
        "  color: #111827;"
        "}"
        "QAbstractItemView::item {"
        "  border: none;"
        "  background: transparent;"
        "  min-height: 34px;"
        "  padding: 0px;"
        "}"
        "QScrollBar:vertical {"
        "  background: transparent;"
        "  width: 6px;"
        "  margin: 4px 2px 4px 0px;"
        "}"
        "QScrollBar::handle:vertical {"
        "  background: rgba(15,23,42,0.16);"
        "  border-radius: 3px;"
        "  min-height: 24px;"
        "}"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
        "  background: transparent; height: 0px;"
        "}");
}

class ModernComboDelegate final : public QStyledItemDelegate
{
public:
    explicit ModernComboDelegate(QComboBox *combo)
        : QStyledItemDelegate(combo)
        , m_combo(combo)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        s.setHeight(36);
        const QString text = index.data(Qt::DisplayRole).toString();
        QFont f = option.font;
        f.setPointSizeF(qMax(9.0, f.pointSizeF()));
        const QFontMetrics fm(f);
        // 给左右留白与右侧对勾预留充足空间
        s.setWidth(qMax(s.width(), fm.horizontalAdvance(text) + 52));
        return s;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setRenderHint(QPainter::TextAntialiasing, true);

        const bool dark = g_dark;
        const bool isHovered = option.state.testFlag(QStyle::State_Selected)
            || option.state.testFlag(QStyle::State_MouseOver);
        const bool isCurrent = m_combo && (index.row() == m_combo->currentIndex());
        const bool enabled = option.state.testFlag(QStyle::State_Enabled);

        const QRectF itemRect = option.rect.adjusted(2, 1, -2, -1);

        // 圆角胶囊高亮底色（彻底去掉 Windows 原生灰框和虚线聚焦框）
        if (isHovered || isCurrent) {
            QColor fill;
            if (isHovered) {
                fill = dark ? QColor(255, 255, 255, 22) : QColor(244, 244, 245);
            } else {
                fill = dark ? QColor(16, 185, 129, 26) : QColor(16, 185, 129, 18);
            }
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            painter->drawRoundedRect(itemRect, 8.0, 8.0);
        }

        // 文本区（为右侧对勾留出 24px）
        const QRectF textRect = itemRect.adjusted(10, 0, isCurrent ? -28 : -10, 0);
        QFont baseFont = option.font;
        if (isCurrent)
            baseFont.setWeight(QFont::DemiBold);
        painter->setFont(baseFont);

        const QColor primaryInk = !enabled
            ? (dark ? QColor(0x63, 0x67, 0x72) : QColor(0xA1, 0xA1, 0xAA))
            : (dark ? QColor(0xF4, 0xF4, 0xF5) : QColor(0x11, 0x18, 0x27));
        const QColor mutedInk = dark ? QColor(0x94, 0x9B, 0xA8) : QColor(0x71, 0x71, 0x7A);

        const QString fullText = index.data(Qt::DisplayRole).toString();
        const QString sep = QStringLiteral(" · ");
        const int sepIdx = fullText.indexOf(sep);

        if (sepIdx > 0) {
            // 长批次/多信息文本：首段主色突出，后续信息柔和次色
            const QString head = fullText.left(sepIdx);
            const QString tail = fullText.mid(sepIdx);
            const QFontMetrics fm(baseFont);
            const int headW = fm.horizontalAdvance(head);

            if (headW < textRect.width() - 24) {
                QRectF headRect = textRect;
                headRect.setWidth(headW + 2);
                painter->setPen(primaryInk);
                painter->drawText(headRect, Qt::AlignVCenter | Qt::AlignLeft, head);

                QFont tailFont = baseFont;
                tailFont.setWeight(QFont::Normal);
                painter->setFont(tailFont);
                painter->setPen(mutedInk);
                QRectF tailRect = textRect.adjusted(headW + 2, 0, 0, 0);
                const QString elidedTail = QFontMetrics(tailFont).elidedText(
                    tail, Qt::ElideRight, qMax(10, qRound(tailRect.width())));
                painter->drawText(tailRect, Qt::AlignVCenter | Qt::AlignLeft, elidedTail);
            } else {
                painter->setPen(primaryInk);
                const QString elided = fm.elidedText(fullText, Qt::ElideMiddle, qRound(textRect.width()));
                painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);
            }
        } else {
            const QFontMetrics fm(baseFont);
            painter->setPen(primaryInk);
            const QString elided = fm.elidedText(fullText, Qt::ElideRight, qRound(textRect.width()));
            painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, elided);
        }

        // 当前选中项：右侧精致圆角对勾
        if (isCurrent) {
            const QColor checkColor = dark ? QColor(0x34, 0xD3, 0x99) : QColor(0x05, 0x96, 0x69);
            const qreal cx = itemRect.right() - 14.0;
            const qreal cy = itemRect.center().y();
            QPen pen(checkColor, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter->setPen(pen);
            painter->setBrush(Qt::NoBrush);
            QPainterPath path;
            path.moveTo(cx - 4.2, cy + 0.1);
            path.lineTo(cx - 1.2, cy + 3.2);
            path.lineTo(cx + 4.4, cy - 3.0);
            painter->drawPath(path);
        }

        painter->restore();
    }

private:
    QPointer<QComboBox> m_combo;
};

class PopupEffectFilter final : public QObject
{
public:
    PopupEffectFilter(QComboBox *combo, QWidget *container)
        : QObject(container)
        , m_combo(combo)
        , m_container(container)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_container && event->type() == QEvent::Show && m_combo && m_container) {
            // 与输入框之间拉开 4px 优雅间距，并确保长文本不被右侧挤裁
            const QRect comboRect(m_combo->mapToGlobal(QPoint(0, 0)), m_combo->size());
            int targetW = m_container->width();
            const QFontMetrics fm(m_combo->font());
            for (int i = 0; i < m_combo->count(); ++i) {
                const int w = fm.horizontalAdvance(m_combo->itemText(i)) + 56;
                if (w > targetW)
                    targetW = w;
            }
            QScreen *screen = QApplication::screenAt(comboRect.center());
            if (screen) {
                const QRect avail = screen->availableGeometry();
                targetW = qMin(targetW, avail.width() - 24);
                int targetX = comboRect.left();
                if (targetX + targetW > avail.right() - 8)
                    targetX = qMax(avail.left() + 8, avail.right() - targetW - 8);
                int targetY = comboRect.bottom() + 4;
                if (targetY + m_container->height() > avail.bottom() - 8) {
                    const int aboveY = comboRect.top() - m_container->height() - 4;
                    if (aboveY >= avail.top() + 8)
                        targetY = aboveY;
                }
                m_container->setGeometry(targetX, targetY, targetW, m_container->height());
            }

            // 轻盈淡入展开动画（130ms OutCubic）
            m_container->setWindowOpacity(0.0);
            if (!m_anim) {
                m_anim = new QPropertyAnimation(m_container, "windowOpacity", this);
                m_anim->setDuration(130);
                m_anim->setEasingCurve(QEasingCurve::OutCubic);
            }
            m_anim->stop();
            m_anim->setStartValue(0.0);
            m_anim->setEndValue(1.0);
            m_anim->start();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPointer<QComboBox> m_combo;
    QPointer<QWidget> m_container;
    QPropertyAnimation *m_anim = nullptr;
};

} // namespace

namespace ModernCombo {

void setDark(bool dark)
{
    g_dark = dark;
}

bool isDark()
{
    return g_dark;
}

void install(QComboBox *combo)
{
    if (!combo)
        return;
    if (combo->property(kInstalledProp).toBool()) {
        applyTheme(combo, g_dark);
        return;
    }
    combo->setProperty(kInstalledProp, true);
    combo->setMaxVisibleItems(10);

    auto *listView = new QListView(combo);
    listView->setFrameShape(QFrame::NoFrame);
    listView->setMouseTracking(true);
    listView->setUniformItemSizes(true);
    listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    listView->setAutoFillBackground(false);
    if (listView->viewport())
        listView->viewport()->setAutoFillBackground(false);
    listView->setItemDelegate(new ModernComboDelegate(combo));
    combo->setView(listView);

    if (QWidget *container = listView->parentWidget()) {
        container->setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        container->setAttribute(Qt::WA_TranslucentBackground, true);
        container->setAutoFillBackground(false);
        container->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
        container->installEventFilter(new PopupEffectFilter(combo, container));
    }

    applyTheme(combo, g_dark);
}

void applyTheme(QComboBox *combo, bool dark)
{
    g_dark = dark;
    if (!combo)
        return;
    if (QAbstractItemView *view = combo->view()) {
        view->setStyleSheet(viewStyleSheet(dark));
        if (view->viewport())
            view->viewport()->update();
    }
}

void applyThemeAll(QWidget *root, bool dark)
{
    g_dark = dark;
    if (!root)
        return;
    const QList<QComboBox *> combos = root->findChildren<QComboBox *>();
    for (QComboBox *combo : combos) {
        install(combo);
        applyTheme(combo, dark);
    }
}

} // namespace ModernCombo
