/***************************************************************************
                                 node.h
                                --------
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

#ifndef NODE_H
#define NODE_H

#include "platform.h"
#include "element.h"

class ViewPainter;


class Node : public Conductor {
  std::list<std::weak_ptr<Element> > _conn;
public:
  Node(int, int);
 ~Node();

  void  paint(ViewPainter*);
  bool  getSelected(int, int);
  void  setName(const QString&, const QString&, int x_=0, int y_=0);
  void  removeConnection(const std::shared_ptr<Element> &);
  void  appendConnection(const std::shared_ptr<Element> &);
  int refcount() { return _conn.size(); }

  std::string label()const;

  std::list<std::weak_ptr<Element> > const& connections() const {return _conn;}
  std::list<std::weak_ptr<Element> > const& connections() {return _conn;}

  QString Name;  // node name used by creation of netlist
  QString DType; // type of node (used by digital files)
  int State;	 // remember some things during some operations

public:
  void connect(std::weak_ptr<Element> x) {
    // assert( .. )??
    mutable_conn().push_back(x);
  }

private:
  std::list<std::weak_ptr<Element> >& mutable_conn() {return _conn;}
};

bool is_wire(std::weak_ptr<Element>);
bool is_wire(Element const*);


#endif
// :vim:ts=8:sw=2:noet:
