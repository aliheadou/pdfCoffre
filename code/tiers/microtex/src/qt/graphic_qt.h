#ifndef GRAPHIC_QT_H_INCLUDED
#define GRAPHIC_QT_H_INCLUDED

#include "graphic/graphic.h"

#include <QFont>
#include <QPainter>
#include <QRawFont>

namespace tex {

/**
 * A font: either one of the files shipped with the library, used directly (the
 * system may have other fonts with the same names), or a font of the system,
 * for the characters that the library does not know.
 */
class Font_qt : public Font {
public:
  explicit Font_qt(const std::string& file);
  Font_qt(const QFont& font, float size) : _font(font), _size(size) {}

  const QRawFont& raw() const { return _raw; }
  const QFont& font() const { return _font; }

  float getSize() const override { return _size; }
  sptr<Font> deriveFont(int style) const override;
  bool operator==(const Font& f) const override;
  bool operator!=(const Font& f) const override { return !(*this == f); }

  /** Fonts are loaded at this size, in pixels, then scaled: no rounding is visible. */
  static constexpr int LOADED = 100;

private:
  QRawFont _raw;
  QFont _font;
  float _size = 1.f;
};

class TextLayout_qt : public TextLayout {
public:
  TextLayout_qt(const std::wstring& src, const sptr<Font_qt>& font);
  void getBounds(Rect& r) override;
  void draw(Graphics2D& g2, float x, float y) override;

private:
  QString _text;
  QFont _font;
  float _scale;
};

/** Draws on a QPainter, from its current transform. The caller saves and restores the painter. */
class Graphics2D_qt : public Graphics2D {
public:
  Graphics2D_qt(QPainter* painter, color c);

  QPainter* painter() const { return _painter; }

  void setColor(color c) override;
  color getColor() const override { return _color; }
  void setStroke(const Stroke& s) override;
  const Stroke& getStroke() const override { return _stroke; }
  void setStrokeWidth(float w) override;
  const Font* getFont() const override { return _font; }
  void setFont(const Font* font) override { _font = static_cast<const Font_qt*>(font); }
  void translate(float dx, float dy) override;
  void scale(float sx, float sy) override;
  void rotate(float angle) override;
  void rotate(float angle, float px, float py) override;
  void reset() override;
  float sx() const override { return _sx; }
  float sy() const override { return _sy; }
  void drawChar(wchar_t c, float x, float y) override;
  void drawText(const std::wstring& t, float x, float y) override;
  void drawLine(float x1, float y1, float x2, float y2) override;
  void drawRect(float x, float y, float w, float h) override;
  void fillRect(float x, float y, float w, float h) override;
  void drawRoundRect(float x, float y, float w, float h, float rx, float ry) override;
  void fillRoundRect(float x, float y, float w, float h, float rx, float ry) override;

private:
  void setPen();

  QPainter* _painter;
  QTransform _start;
  color _color;
  Stroke _stroke;
  const Font_qt* _font = nullptr;
  float _sx = 1.f, _sy = 1.f;
};

}  // namespace tex

#endif  // GRAPHIC_QT_H_INCLUDED
