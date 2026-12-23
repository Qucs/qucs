/***************************************************************************
                                 element.h
                                -----------
    begin                : Sat Sep 20 2003
    copyright            : (C) 2003 by Michael Margraf
    email                : michael.margraf@alumni.tu-berlin.de
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

/** \file element.h
  * \brief Defines drawing elements for schematics
  *
  * element.h contains definitions of various drawing elements used
  * used to render schematics and the schematic symbols. The following
  * structs are defined to hold information on various drawing types:
  *
  *    Line
  *    Arc
  *    Area
  *    Port
  *    Text
  *    Property
  *
  * The Element class is also defined here which is a superclass
  * of every component symbol.
  *
  */

#ifndef ELEMENT_H
#define ELEMENT_H

#include "platform.h"
#include <QPen>
#include <QBrush>

class Node;
class QPainter;
class WireLabel;
class Schematic;

namespace qucs {
  struct Line {
    Line(int _x1, int _y1, int _x2, int _y2, QPen _style)
        : x1(_x1), y1(_y1), x2(_x2), y2(_y2), style(_style) {}
    int   x1, y1, x2, y2;
    QPen  style;
  };

  struct Arc {
    Arc(int _x, int _y, int _w, int _h, int _angle, int _arclen, QPen _style)
        : x(_x), y(_y), w(_w), h(_h), angle(_angle),
          arclen(_arclen), style(_style) {}
    int   x, y, w, h, angle, arclen;
    QPen  style;
  };

  struct Area {
    Area(int _x, int _y, int _w, int _h, QPen _Pen,
    QBrush _Brush = QBrush(Qt::NoBrush))
          : x(_x), y(_y), w(_w), h(_h), Pen(_Pen), Brush(_Brush) {}
    int    x, y, w, h;
    QPen   Pen;
    QBrush Brush;    // filling style/color
  };

  struct Port {
    Port() {}
    Port(int _x, int _y, bool _avail=true) : x(_x), y(_y), avail(_avail) {}
	 bool operator==(const Port& p) const{
		 // a port is essentially a pointer to a Node.
		 // hence equality is "points to the same"
		 // This will be easier with c++26
		 return !operator!=(p);
	 }
	 bool operator!=(const Port& p) const{
		 return Connection.owner_before(p.Connection)
		     || p.Connection.owner_before(Connection);
	 }
	 // BUG private:
    int   x, y;
    bool  avail;
    QString Type;
    std::weak_ptr<Node> Connection;
    std::shared_ptr<Node> getConnection() const { return Connection.lock(); }
  };

  struct Text {
    Text(int _x, int _y, const QString& _s, QColor _Color = QColor(0,0,0),
    float _Size = 10.0, float _mCos=1.0, float _mSin=0.0)
    : x(_x), y(_y), s(_s), Color(_Color), Size(_Size),
            mSin(_mSin), mCos(_mCos) { over = under = false; }
    int	  x, y;
    QString s;
    QColor  Color;
    float	  Size, mSin, mCos; // font size and rotation coefficients
    bool	  over, under;      // text attributes
  };

  struct Property {
    Property(const QString& _Name="", const QString& _Value="",
      bool _display=false, const QString& Desc="")
          : Name(_Name), Value(_Value), display(_display), Description(Desc) {}
    QString Name, Value;
    bool    display;   // show on schematic or not ?
    QString Description;
  };
}

// valid values for Element.Type
// The 4 least significant bits of each value are reserved for special
// additionals !!!
#define isDummyElement    0
#define isSpecialMask    -16

#define isComponent        0x30000
#define isComponentText    0x30002
#define isAnalogComponent  0x10000
#define isDigitalComponent 0x20000

#define isGraph            0x0020
#define isNode             0x0040
#define isMarker           0x0080
#define isWire             0x0100

#define isPainting         0x2000
#define isPaintingResize   0x2001

#define isLabel            0x4000
#define isHWireLabel       0x4020
#define isVWireLabel       0x4040
#define isNodeLabel        0x4080
#define isMovingLabel      0x4001
#define isHMovingLabel     0x4002
#define isVMovingLabel     0x4004

#define isDiagram          0x8000
#define isDiagramResize    0x8001
#define isDiagramHScroll   0x8002
#define isDiagramVScroll   0x8003


/** \class Element
  * \brief Superclass of all schematic drawing elements
  *
  *
  */
class Element {
  // center and relative boundings
  int  _cx{0}, _cy{0}, _x1{0}, _y1{0}, _x2{0}, _y2{0};
public:
  Element();
  virtual ~Element();

  virtual void paintScheme(Schematic *);
  virtual void paintScheme(QPainter *);
  virtual void setCenter(int, int, bool relative=false);
  virtual void getCenter(int&, int&);

  bool isSelected;
  int  Type;    // whether it is Component, Wire, ...

protected:
public: // BUG: called in marker.cpp and dumpPainting etc.
  int cx() const {return _cx;}
  int cy() const {return _cy;}
  int x1() const {return _x1;}
  int y1() const {return _y1;}
  int x2() const {return _x2;}
  int y2() const {return _y2;}

protected:
public: // BUG: used in various places, needs work
  void set_cx(int i) {_cx=i;}
  void set_cy(int i) {_cy=i;}
  void set_x1(int i) {_x1=i;}
  void set_y1(int i) {_y1=i;}
  void set_x2(int i) {_x2=i;}
  void set_y2(int i) {_y2=i;}

public:
  virtual std::string dev_type()const {return "";}
  virtual void set_dev_type(std::string const&) {}

public:
  // std::string attr_add()const {return "";}
  virtual std::string attr_get()const {return "";}
};


/** \class Conductor
  * \brief label for Node and Wire classes
  *
  */
// BUG. wrong file.
class Conductor : public Element {
public:
  std::shared_ptr<WireLabel> Label;
};

#endif
