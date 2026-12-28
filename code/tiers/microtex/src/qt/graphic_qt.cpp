#include "qt/graphic_qt.h"

#include <QFontMetricsF>
#include <QGlyphRun>
#include <QGuiApplication>
#include <QtMath>

using namespace tex;
using namespace std;

/** The fonts are in the resources of the program. */
string tex::RES_BASE = ":/latex";

static QColor toQColor(color c) {
  return QColor(color_r(c), color_g(c), color_b(c), color_a(c));
}

Font_qt::Font_qt(const string& file)
  : _raw(QString::fromStdString(file), LOADED, QFont::PreferNoHinting) {
  if (!_raw.isValid()) throw ex_invalid_state("Missing font: " + file);
}

sptr<Font> Font_qt::deriveFont(int style) const {
  QFont f(_font);
  f.setBold(style & BOLD);
  f.setItalic(style & ITALIC);
  return sptrOf<Font_qt>(f, _size);
}

bool Font_qt::operator==(const Font& f) const {
  const auto& o = static_cast<const Font_qt&>(f);
  return _raw == o._raw && _font == o._font && _size == o._size;
}

Font* Font::create(const string& file, float) {
  return new Font_qt(file);
}

sptr<Font> Font::_create(const string&, int style, float size) {
  // The names asked for are generic: take the font of the program.
  QFont f = QGuiApplication::font();
  f.setPixelSize(Font_qt::LOADED);
  return Font_qt(f, size).deriveFont(style);
}

TextLayout_qt::TextLayout_qt(const wstring& src, const sptr<Font_qt>& f)
  : _text(QString::fromStdWString(src)), _font(f->font()), _scale(f->getSize() / Font_qt::LOADED) {
  _text.remove(QChar(u'\0'));
}

void TextLayout_qt::getBounds(Rect& r) {
  const QRectF b = QFontMetricsF(_font).boundingRect(_text);
  r.x = b.left() * _scale;
  r.y = b.top() * _scale;
  r.w = b.width() * _scale;
  r.h = b.height() * _scale;
}

void TextLayout_qt::draw(Graphics2D& g2, float x, float y) {
  QPainter* p = static_cast<Graphics2D_qt&>(g2).painter();
  p->save();
  p->translate(x, y);
  p->scale(_scale, _scale);
  p->setFont(_font);
  p->drawText(QPointF(0, 0), _text);
  p->restore();
}

sptr<TextLayout> TextLayout::create(const wstring& src, const sptr<Font>& font) {
  return sptrOf<TextLayout_qt>(src, static_pointer_cast<Font_qt>(font));
}

Graphics2D_qt::Graphics2D_qt(QPainter* painter, color c)
  : _painter(painter), _start(painter->transform()), _color(c) {
  setPen();
}

void Graphics2D_qt::setPen() {
  static const map<Cap, Qt::PenCapStyle> caps{{CAP_ROUND, Qt::RoundCap}, {CAP_SQUARE, Qt::SquareCap}, {CAP_BUTT, Qt::FlatCap}};
  static const map<Join, Qt::PenJoinStyle> joins{{JOIN_BEVEL, Qt::BevelJoin}, {JOIN_ROUND, Qt::RoundJoin}, {JOIN_MITER, Qt::MiterJoin}};
  QPen pen(toQColor(_color), _stroke.lineWidth, Qt::SolidLine, caps.at(_stroke.cap), joins.at(_stroke.join));
  pen.setMiterLimit(_stroke.miterLimit);
  _painter->setPen(pen);
}

void Graphics2D_qt::setColor(color c) {
  _color = c;
  setPen();
}

void Graphics2D_qt::setStroke(const Stroke& s) {
  _stroke = s;
  setPen();
}

void Graphics2D_qt::setStrokeWidth(float w) {
  _stroke.lineWidth = w;
  setPen();
}

void Graphics2D_qt::translate(float dx, float dy) {
  _painter->translate(dx, dy);
}

void Graphics2D_qt::scale(float sx, float sy) {
  _sx *= sx;
  _sy *= sy;
  _painter->scale(sx, sy);
}

void Graphics2D_qt::rotate(float angle) {
  _painter->rotate(qRadiansToDegrees(angle));
}

void Graphics2D_qt::rotate(float angle, float px, float py) {
  _painter->translate(px, py);
  _painter->rotate(qRadiansToDegrees(angle));
  _painter->translate(-px, -py);
}

void Graphics2D_qt::reset() {
  _painter->setTransform(_start);
  _sx = _sy = 1.f;
}

void Graphics2D_qt::drawChar(wchar_t c, float x, float y) {
  drawText(wstring(1, c), x, y);
}

void Graphics2D_qt::drawText(const wstring& t, float x, float y) {
  const QRawFont& f = _font->raw();
  QGlyphRun run;
  run.setRawFont(f);
  run.setGlyphIndexes(f.glyphIndexesForString(QString::fromStdWString(t)));
  QList<QPointF> places;
  double width = 0;
  for (const QPointF& a : f.advancesForGlyphIndexes(run.glyphIndexes())) {
    places << QPointF(width, 0);
    width += a.x();
  }
  run.setPositions(places);
  constexpr double s = 1. / Font_qt::LOADED;
  _painter->save();
  _painter->translate(x, y);
  _painter->scale(s, s);
  _painter->drawGlyphRun(QPointF(0, 0), run);
  _painter->restore();
}

void Graphics2D_qt::drawLine(float x1, float y1, float x2, float y2) {
  _painter->drawLine(QPointF(x1, y1), QPointF(x2, y2));
}

void Graphics2D_qt::drawRect(float x, float y, float w, float h) {
  _painter->drawRect(QRectF(x, y, w, h));
}

void Graphics2D_qt::fillRect(float x, float y, float w, float h) {
  _painter->fillRect(QRectF(x, y, w, h), toQColor(_color));
}

void Graphics2D_qt::drawRoundRect(float x, float y, float w, float h, float rx, float ry) {
  _painter->drawRoundedRect(QRectF(x, y, w, h), rx, ry);
}

void Graphics2D_qt::fillRoundRect(float x, float y, float w, float h, float rx, float ry) {
  _painter->save();
  _painter->setPen(Qt::NoPen);
  _painter->setBrush(toQColor(_color));
  _painter->drawRoundedRect(QRectF(x, y, w, h), rx, ry);
  _painter->restore();
}
