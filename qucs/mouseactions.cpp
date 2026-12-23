/***************************************************************************
                              mouseactions.cpp
                             ------------------
    begin                : Thu Aug 28 2003
    copyright            : (C) 2003 by Michael Margraf
    email                : michael.margraf@alumni.tu-berlin.de
 ***************************************************************************/

/* Copyright (C) 2014 Guilherme Brondani Torri <guitorri@gmail.com>        */

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/
#include "platform.h"
#include "qucs.h"
#include "node.h"
#include "schematic.h"
#include "mouseactions.h"
#include "module.h"
#include "components/opt_sim.h"
#include "components/component.h"
#include "components/spicedialog.h"
#include "components/spicefile.h"
#include "components/optimizedialog.h"
#include "components/componentdialog.h"
#include "components/vacomponent.h"
#include "diagrams/diagramdialog.h"
#include "diagrams/markerdialog.h"
#include "diagrams/tabdiagram.h"
#include "diagrams/timingdiagram.h"
#include "dialogs/labeldialog.h"

#include <QTextStream>
#include <QMouseEvent>
#include <QClipboard>
#include <QApplication>
#include <QMessageBox>
#include <QMenu>
#include <QEvent>
#include <QAction>
#include <QLineEdit>
#include <QDebug>

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>


#define  DOC_X_POS(x)  (int(float(x)/Doc->Scale) + Doc->ViewX1)
#define  DOC_Y_POS(y)  (int(float(y)/Doc->Scale) + Doc->ViewY1)
#define  DOC_X_FPOS    (float(Event->pos().x())/Doc->Scale + float(Doc->ViewX1))
#define  DOC_Y_FPOS    (float(Event->pos().y())/Doc->Scale + float(Doc->ViewY1))

#define  SCR_X_POS(x)  int(float(x - Doc->ViewX1) * Doc->Scale)
#define  SCR_Y_POS(y)  int(float(y - Doc->ViewY1) * Doc->Scale)

QAction *formerAction;   // remember action before drag n'drop etc.


MouseActions::MouseActions(QucsApp* App_)
{
  App = App_; // pointer to main app
  selElem  = 0;  // no component/diagram is selected
  isMoveEqual = false;  // mouse cursor move x and y the same way
  focusElement = 0; //element being interacted with mouse

  // ...............................................................
  // initialize menu appearing by right mouse button click on component
  ComponentMenu = new QMenu(QucsMain);
  focusMEvent   = new QMouseEvent(QEvent::MouseButtonPress, QPoint(0,0),
                  Qt::NoButton, Qt::NoButton, Qt::NoModifier);
}


MouseActions::~MouseActions()
{
  delete ComponentMenu;
  delete focusMEvent;
}

// -----------------------------------------------------------
void MouseActions::setPainter(Schematic *Doc)
{
  // contents to viewport transformation

  Doc->PostPaintEvent(_Translate,-Doc->contentsX(), -Doc->contentsY());
  Doc->PostPaintEvent(_Scale,Doc->Scale, Doc->Scale);
  Doc->PostPaintEvent(_Translate,-Doc->ViewX1, -Doc->ViewY1);
  Doc->PostPaintEvent(_DotLine);
  Doc->PostPaintEvent(_NotRop);

}

// -----------------------------------------------------------
bool MouseActions::pasteElements(Schematic *Doc)
{
  QClipboard *cb = QApplication::clipboard();   // get system clipboard
  QString s = cb->text(QClipboard::Clipboard);
  QTextStream stream(&s, QIODevice::ReadOnly);
  movingElements.clear();
  if(!Doc->paste(&stream, movingElements)) return false;

  int xmax, xmin, ymax, ymin;
  xmin = ymin = INT_MAX;
  xmax = ymax = INT_MIN;
  // First, get the max and min coordinates of all selected elements.
  for(auto i = movingElements.begin(); i != movingElements.end(); ++i) {
    auto pe = i.ref();
    if(pe->Type == isWire) {
      if(pe->x1() < xmin) xmin = pe->x1();
      if(pe->x2() > xmax) xmax = pe->x2();
      if(pe->y1() < ymin) ymin = pe->y1();
      if(pe->y2() > ymax) ymax = pe->y2();
    }
    else {
      if(pe->cx() < xmin) xmin = pe->cx();
      if(pe->cx() > xmax) xmax = pe->cx();
      if(pe->cy() < ymin) ymin = pe->cy();
      if(pe->cy() > ymax) ymax = pe->cy();
    }
  }

  xmin = -((xmax+xmin) >> 1);   // calculate midpoint
  ymin = -((ymax+ymin) >> 1);
  Doc->setOnGrid(xmin, ymin);

  // moving with mouse cursor in the midpoint
  for(auto i = movingElements.begin(); i != movingElements.end(); ++i) {
    auto pe = i.ref();
    if(pe->Type & isLabel) {
      pe->set_cx(pe->cx() + xmin); pe->set_x1(pe->x1() + xmin);
      pe->set_cy(pe->cy() + ymin); pe->set_y1(pe->y1() + ymin);
    }
    else
      pe->setCenter(xmin, ymin, true);
  }

  return true;
}

// -----------------------------------------------------------
void MouseActions::editLabel(Schematic *Doc, const std::shared_ptr<WireLabel> &pl)
{
  LabelDialog *Dia = new LabelDialog(pl, Doc);
  int Result = Dia->exec();
  if(Result == 0) return;

  QString Name  = Dia->NodeName->text();
  QString Value = Dia->InitValue->text();
  delete Dia;

  if(Name.isEmpty() && Value.isEmpty()) { // if nothing entered, delete label
    pl->pOwner->Label = 0;   // delete name of wire
  }
  else {
/*    Name.replace(' ', '_');	// label must not contain spaces
    while(Name.at(0) == '_') Name.remove(0,1);  // must not start with '_'
    if(Name.isEmpty()) return;
    if(Name == pl->Name) return;*/
    if(Result == 1) return;  // nothing changed

    int old_x2 = pl->x2();
    pl->setName(Name);   // set new name
    pl->initValue = Value;
    if(pl->cx() > (pl->x1()+(pl->x2()>>1)))
      pl->set_x1(pl->x1() - (pl->x2() - old_x2)); // don't change position due to text width
  }

  Doc->sizeOfAll(Doc->UsedX1, Doc->UsedY1, Doc->UsedX2, Doc->UsedY2);
  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
// Reinserts all elements (moved by the user) back into the schematic.
void MouseActions::endElementMoving(Schematic *Doc, SharedObjectList<Element> &movElements)
{
  for(auto i = movElements.begin(); i != movElements.end(); ++i) {
    auto pe = i.ref();
//    pe->isSelected = false;  // deselect first (maybe afterwards pe == NULL)
    switch(pe->Type) { // FIXME: use casts.
      case isWire:
        {
          auto pw = std::dynamic_pointer_cast<Wire>(pe);
          if(pe->x1() == pe->x2())
            if(pe->y1() == pe->y2()) {
              // Delete wires with zero length, but preserve label.
              if(pw->Label) {
                Doc->insertNodeLabel(pw->Label);
                pw->Label = 0;
              }
              break;
            }

          Doc->insertWire(pw);
        }
	break;
      case isDiagram:
        Doc->Diagrams->append(std::dynamic_pointer_cast<Diagram>(pe));
	break;
      case isPainting:
        Doc->Paintings->append(std::dynamic_pointer_cast<Painting>(pe));
	break;
      case isComponent:
      case isAnalogComponent:
      case isDigitalComponent:
        Doc->insertRawComponent(std::dynamic_pointer_cast<Component>(pe), false);
	break;
      case isMovingLabel:
      case isHMovingLabel:
      case isVMovingLabel:
        Doc->insertNodeLabel(std::dynamic_pointer_cast<WireLabel>(pe));
	break;
      case isMarker:
        assert(std::dynamic_pointer_cast<Marker>(pe));
	break;
    }
  }

  movElements.clear();
  if((MAx3 != 0) || (MAy3 != 0))  // moved or put at the same place ?
    Doc->setChanged(true, true);

  // enlarge viewarea if components lie outside the view
  Doc->sizeOfAll(Doc->UsedX1, Doc->UsedY1, Doc->UsedX2, Doc->UsedY2);
  Doc->enlargeView(Doc->UsedX1, Doc->UsedY1, Doc->UsedX2, Doc->UsedY2);
  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
// Moves elements in "movElements" by x/y
void MouseActions::moveElements(SharedObjectList<Element> &movElements, int x, int y)
{
  for(auto i = movElements.begin(); i != movElements.end(); ++i) {
    auto pe = i.ref();
    if(pe->Type == isWire) {
      auto pw = std::dynamic_pointer_cast<Wire>(pe);   // connected wires are not moved completely

      if(((uintptr_t)pw->ports(0)) > 3) {
	pw->set_x1(pw->x1() + x); pw->set_y1(pw->y1() + y);
	if(pw->Label) { pw->Label->set_cx(pw->Label->cx() + x); pw->Label->set_cy(pw->Label->cy() + y); }
      }
      else {  if((uintptr_t)(pw->ports(0)) & 1) { pw->set_x1(pw->x1() + x); }
              if((uintptr_t)(pw->ports(0)) & 2) { pw->set_y1(pw->y1() + y); } }

      if(((uintptr_t)pw->ports(1)) > 3) { pw->set_x2(pw->x2() + x); pw->set_y2(pw->y2() + y); }
      else {  if((uintptr_t)(pw->ports(1)) & 1) { pw->set_x2(pw->x2() + x); }
              if((uintptr_t)(pw->ports(1)) & 2) { pw->set_y2(pw->y2() + y); } }

      if(pw->Label) {      // root of node label must lie on wire
        if(pw->Label->cx() < pw->x1()) pw->Label->set_cx(pw->x1());
        if(pw->Label->cy() < pw->y1()) pw->Label->set_cy(pw->y1());
        if(pw->Label->cx() > pw->x2()) pw->Label->set_cx(pw->x2());
        if(pw->Label->cy() > pw->y2()) pw->Label->set_cy(pw->y2());
      }

    }
    else pe->setCenter(x, y, true);
  }
}


// ***********************************************************************
// **********                                                   **********
// **********       Functions for serving mouse moving          **********
// **********                                                   **********
// ***********************************************************************
void MouseActions::MMoveElement(Schematic *Doc, QMouseEvent *Event)
{
  if(selElem == 0) return;

//  qDebug() << "MMoveElement got selElem";

  int x_evt  = Event->pos().x(); // Use x_evt, y_evt to avoid conflict with member x, y in some classes
  int y_evt  = Event->pos().y();
  int fx = DOC_X_POS(x_evt);
  int fy = DOC_Y_POS(y_evt);
  int gx = fx;
  int gy = fy;
  Doc->setOnGrid(gx, gy);


  //QPainter painter(Doc->viewport());
  setPainter(Doc);

  if(selElem->Type == isPainting) {
    Doc->PostPaintEvent (_NotRop, 0,0,0,0);
    x_evt -= Doc->contentsX();
    y_evt -= Doc->contentsY();
    std::dynamic_pointer_cast<Painting>(selElem)->MouseMoving(Doc, x_evt, y_evt, gx, gy,
                                                              Doc, x_evt, y_evt, drawn);
    drawn = true;
    Doc->viewport()->update();
    return;
  }  // of "if(isPainting)"


  // ********** it is a component or diagram
  if(drawn) selElem->paintScheme(Doc); // erase old scheme
  drawn = true;

//  Component *comp = (Component*)selElem;
  //qDebug() << "desc" << comp->Description << "gx" << gx << "gy" << gy;

  selElem->setCenter(gx, gy);
  selElem->paintScheme(Doc); // paint scheme at new position
  Doc->viewport()->update();
}

/**
 * @brief draws wire aiming cross on Document view
 * @param Doc - pointer to Schematics object
 * @param fx  - document x-coordinate of center
 * @param fy  - document x-coordinate of center
 */
static void paintAim(Schematic *Doc, int fx,int fy){
	//let we reserve couple of points at the edges of lines for some aesthetics,
	//and visual check that our calculations has fit the widget window.
	const int ldelta = 2;

	//left and upper edges of our lines
	int lx0 = DOC_X_POS(Doc->contentsX()+ldelta);
	int ly0 = DOC_Y_POS(Doc->contentsY()+ldelta);

	//right and bottom edges
	int lx1 = DOC_X_POS(Doc->contentsX()+Doc->viewport()->width()-1-ldelta);
	int ly1 = DOC_Y_POS(Doc->contentsY()+Doc->viewport()->height()-1-ldelta);

	//post line paint events
	Doc->PostPaintEvent (_Line, lx0, fy, lx1, fy);
	Doc->PostPaintEvent (_Line, fx, ly0, fx, ly1);
}

//paint ghost line - horizontal
static void paintGhostLineH(Schematic *Doc, int fx,int fy, int fxx){
	Doc->PostPaintEvent (_Line, fx, fy-1, fxx, fy-1);
	Doc->PostPaintEvent (_Line, fx, fy+1, fxx, fy+1);
}

//paint ghost line - vertical
static void paintGhostLineV(Schematic *Doc, int fx, int fy, int fyy){
	Doc->PostPaintEvent (_Line, fx-1, fy, fx-1, fyy);
	Doc->PostPaintEvent (_Line, fx+1, fy, fx+1, fyy);
}


// -----------------------------------------------------------
/**
 * @brief MouseActions::MMoveWire2 Paint wire as it is being drawn with mouse.
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveWire2(Schematic *Doc, QMouseEvent *Event)
{
  MAx2  = DOC_X_POS(Event->pos().x());
  MAy2  = DOC_Y_POS(Event->pos().y());
  Doc->setOnGrid(MAx2, MAy2);
  paintAim(Doc,MAx2,MAy2); //let we paint aim cross

  //because cross slightly masks a wire, let we make wire thicker
  //better to make it by increasing of pen, but here we cannot access
  //pen
  if(MAx1 == 0) {
	paintGhostLineV(Doc,MAx3,MAy3,MAy2);
	paintGhostLineH(Doc,MAx3,MAy2,MAx2);
  }
  else {
	paintGhostLineH(Doc,MAx3,MAy3,MAx2);
	paintGhostLineV(Doc,MAx2,MAy3,MAy2);
  }

  QucsMain->MouseDoubleClickAction = &MouseActions::MDoubleClickWire2;
  Doc->viewport()->update();
}


/**
 * @brief MouseActions::MMoveWire1 Paint hair cross for "insert wire" mode
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveWire1(Schematic *Doc, QMouseEvent *Event)
{
  MAx3 = DOC_X_POS(Event->pos().x());
  MAy3 = DOC_Y_POS(Event->pos().y());
  Doc->setOnGrid(MAx3, MAy3);
  paintAim(Doc,MAx3,MAy3);
  MAx2 = DOC_X_POS(Doc->contentsX()+Doc->viewport()->width()-1-2);
  MAx2 = DOC_Y_POS(Doc->contentsY()+Doc->viewport()->height()-1-2);
  Doc->viewport()->update();
}


/**
 * @brief MouseActions::MMoveSelect Paints a rectangle for select area.
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveSelect(Schematic *Doc, QMouseEvent *Event)
{
  //qDebug() << "MMoveSelect " << "select area";
  MAx2 = DOC_X_POS(Event->pos().x()) - MAx1;
  MAy2 = DOC_Y_POS(Event->pos().y()) - MAy1;
  if(isMoveEqual) {    // x and y size must be equal ?
    if(abs(MAx2) > abs(MAy2)) {
      if(MAx2<0) MAx2 = -abs(MAy2); else MAx2 = abs(MAy2);
    }
    else { if(MAy2<0) MAy2 = -abs(MAx2); else MAy2 = abs(MAx2); }
  }

  Doc->PostPaintEvent (_Rect, MAx1, MAy1, MAx2, MAy2);
}

// -----------------------------------------------------------
void MouseActions::MMoveResizePainting(Schematic *Doc, QMouseEvent *Event)
{
  setPainter(Doc);

  MAx1 = DOC_X_POS(Event->pos().x());
  MAy1 = DOC_Y_POS(Event->pos().y());
  Doc->setOnGrid(MAx1, MAy1);
  std::dynamic_pointer_cast<Painting>(selElem)->MouseResizeMoving(MAx1, MAy1, Doc);
}

// -----------------------------------------------------------
// Moves components by keeping the mouse button pressed.
void MouseActions::MMoveMoving(Schematic *Doc, QMouseEvent *Event)
{

  setPainter(Doc);

  MAx2 = DOC_X_POS(Event->pos().x());
  MAy2 = DOC_Y_POS(Event->pos().y());

  Doc->setOnGrid(MAx2, MAy2);
  MAx3 = MAx1 = MAx2 - MAx1;
  MAy3 = MAy1 = MAy2 - MAy1;

  movingElements.clear();
  Doc->copySelectedElements(movingElements);
  Doc->viewport()->update();

  // Changes the position of all moving elements by dx/dy
  for(auto i = movingElements.begin(); i != movingElements.end(); ++i) {
    auto pe = i.ref();
    if(pe->Type == isWire) {
      auto pw = std::dynamic_pointer_cast<Wire>(pe);   // connecting wires are not moved completely

      if(((uintptr_t)pw->ports(0)) > 3) { pw->set_x1(pw->x1() + MAx1); pw->set_y1(pw->y1() + MAy1); }
      else {  if((uintptr_t)(pw->ports(0)) & 1) { pw->set_x1(pw->x1() + MAx1); }
              if((uintptr_t)(pw->ports(0)) & 2) { pw->set_y1(pw->y1() + MAy1); } }

      if(((uintptr_t)pw->ports(1)) > 3) { pw->set_x2(pw->x2() + MAx1); pw->set_y2(pw->y2() + MAy1); }
      else {  if((uintptr_t)(pw->ports(1)) & 1) { pw->set_x2(pw->x2() + MAx1); }
              if((uintptr_t)(pw->ports(1)) & 2) { pw->set_y2(pw->y2() + MAy1); } }

      if(pw->Label) {      // root of node label must lie on wire
        if(pw->Label->cx() < pw->x1()) pw->Label->set_cx(pw->x1());
        if(pw->Label->cy() < pw->y1()) pw->Label->set_cy(pw->y1());
        if(pw->Label->cx() > pw->x2()) pw->Label->set_cx(pw->x2());
        if(pw->Label->cy() > pw->y2()) pw->Label->set_cy(pw->y2());
      }

    }
    else pe->setCenter(MAx1, MAy1, true);

  pe->paintScheme(Doc);
  }

  drawn = true;
  MAx1 = MAx2;
  MAy1 = MAy2;
  QucsMain->MouseMoveAction = &MouseActions::MMoveMoving2;
  QucsMain->MouseReleaseAction = &MouseActions::MReleaseMoving;

}

// -----------------------------------------------------------
// Moves components by keeping the mouse button pressed.
void MouseActions::MMoveMoving2(Schematic *Doc, QMouseEvent *Event)
{
  setPainter(Doc);

  MAx2 = DOC_X_POS(Event->pos().x());
  MAy2 = DOC_Y_POS(Event->pos().y());

  if(drawn) // erase old scheme
    for(auto i = movingElements.begin(); i != movingElements.end(); ++i) {
      auto pe = i.ref();
      pe->paintScheme(Doc);
//      if(pe->Type == isWire)  if(((Wire*)pe)->Label)
//        if(!((Wire*)pe)->Label->isSelected)
//          ((Wire*)pe)->Label->paintScheme(&painter);
    }

  drawn = true;
  if (!Event->modifiers().testFlag(Qt::ControlModifier))
    Doc->setOnGrid(MAx2, MAy2);  // use grid only if CTRL key not pressed
  MAx1 = MAx2 - MAx1;
  MAy1 = MAy2 - MAy1;
  MAx3 += MAx1;  MAy3 += MAy1;   // keep track of the complete movement

  moveElements(movingElements, MAx1, MAy1);  // moves elements by MAx1/MAy1

  // paint afterwards to avoid conflict between wire and label painting
  for(auto i = movingElements.begin(); i != movingElements.end(); ++i) {
    i->paintScheme(Doc);
//    if(pe->Type == isWire)  if(((Wire*)pe)->Label)
//      if(!((Wire*)pe)->Label->isSelected)
//        ((Wire*)pe)->Label->paintScheme(&painter);
  }

  MAx1 = MAx2;
  MAy1 = MAy2;
}


/**
 * @brief MouseActions::MMovePaste Moves components after paste from clipboard.
 * @param Doc
 * @param Event
 */
void MouseActions::MMovePaste(Schematic *Doc, QMouseEvent *Event)
{
  MAx1 = DOC_X_POS(Event->pos().x());
  MAy1 = DOC_Y_POS(Event->pos().y());
  moveElements(Doc,MAx1,MAy1);
  paintElementsScheme(Doc);

  drawn = true;
  QucsMain->MouseMoveAction = &MouseActions::MMoveMoving2;
  QucsMain->MouseReleaseAction = &MouseActions::MReleasePaste;
}

// -----------------------------------------------------------
// Moves scroll bar of diagram (e.g. tabular) according the mouse cursor.
void MouseActions::MMoveScrollBar(Schematic *Doc, QMouseEvent *Event)
{
  auto d = std::dynamic_pointer_cast<TabDiagram>(focusElement);
  int x_evt = DOC_X_POS(Event->pos().x()); // Use x_evt, y_evt to avoid conflict
  int y_evt = DOC_Y_POS(Event->pos().y());

  if(d->scrollTo(MAx2, x_evt - MAx1, y_evt - MAy1)) {
    Doc->setChanged(true, true, 'm'); // 'm' = only the first time

// FIXME #warning QPainter p(Doc->viewport());
    // FIXME #warning ViewPainter Painter;
    // FIXME #warning Painter.init(&p, Doc->Scale, -Doc->ViewX1, -Doc->ViewY1,
// FIXME #warning                  Doc->contentsX(), Doc->contentsY());
// FIXME #warning     Painter.fillRect(d->cx-d->x1, d->cy-d->y2, d->x2+d->x1, d->y2+d->y1,
// FIXME #warning                      QucsSettings.BGColor);
// FIXME #warning     d->paint(&Painter);
  }
}


/**
* @brief MouseActions::MMoveDelete
*   Paints a cross under the mouse cursor to show the delete mode.
* @param Doc Schematic document
* @param Event
*/
void MouseActions::MMoveDelete(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  // cannot draw on the viewport, it is displaced by the size of dock and toolbar
  Doc->PostPaintEvent (_Line, MAx3-15, MAy3-15, MAx3+15, MAy3+15,0,0,false);
  Doc->PostPaintEvent (_Line, MAx3-15, MAy3+15, MAx3+15, MAy3-15,0,0,false);
}


/**
 * @brief MouseActions::MMoveLabel Paints a label above the mouse cursor for "set wire label".
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveLabel(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  // paint marker
  Doc->PostPaintEvent (_Line, MAx3, MAy3, MAx3+10, MAy3-10);
  Doc->PostPaintEvent (_Line, MAx3+10, MAy3-10, MAx3+20, MAy3-10);
  Doc->PostPaintEvent (_Line, MAx3+10, MAy3-10, MAx3+10, MAy3-17);

  // paint A
  Doc->PostPaintEvent (_Line, MAx3+12, MAy3-12, MAx3+15, MAy3-23);
  Doc->PostPaintEvent (_Line, MAx3+14, MAy3-17, MAx3+17, MAy3-17);
  Doc->PostPaintEvent (_Line, MAx3+19, MAy3-12, MAx3+16, MAy3-23);
}


/**
 * @brief MouseActions::MMoveMarker Paints a triangle above the mouse for "set marker on graph"
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveMarker(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Line, MAx3, MAy3-2, MAx3-8, MAy3-10);
  Doc->PostPaintEvent (_Line, MAx3+1, MAy3-3, MAx3+8, MAy3-10);
  Doc->PostPaintEvent (_Line, MAx3-7, MAy3-10, MAx3+7, MAy3-10);
}


/**
 * @brief MouseActions::MMoveMirrorX Paints rounded "mirror about y axis" mouse cursor
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveMirrorY(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Line, MAx3-11, MAy3-4, MAx3-9, MAy3-9);
  Doc->PostPaintEvent (_Line, MAx3-11, MAy3-3, MAx3-6, MAy3-3);
  Doc->PostPaintEvent (_Line, MAx3+11, MAy3-4, MAx3+9, MAy3-9);
  Doc->PostPaintEvent (_Line, MAx3+11, MAy3-3, MAx3+6, MAy3-3);
  Doc->PostPaintEvent (_Arc, MAx3-10, MAy3-8, 21, 10, 16*20, 16*140,false);
}


/**
 * @brief MouseActions::MMoveMirrorX Paints rounded "mirror about x axis" mouse cursor
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveMirrorX(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Line, MAx3-4, MAy3-11, MAx3-9, MAy3-9);
  Doc->PostPaintEvent (_Line, MAx3-3, MAy3-11, MAx3-3, MAy3-6);
  Doc->PostPaintEvent (_Line, MAx3-4, MAy3+11, MAx3-9, MAy3+9);
  Doc->PostPaintEvent (_Line, MAx3-3, MAy3+11, MAx3-3, MAy3+6);
  Doc->PostPaintEvent (_Arc, MAx3-8, MAy3-10, 10, 21, 16*110, 16*140,false);
}

/**
 * @brief MouseActions::MMoveMirrorX Paints "rotate" mouse cursor
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveRotate(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Line, MAx3-6, MAy3+8, MAx3-6, MAy3+1);
  Doc->PostPaintEvent (_Line, MAx3-7, MAy3+8, MAx3-12, MAy3+8);
  Doc->PostPaintEvent (_Arc, MAx3-10, MAy3-10, 21, 21, -16*20, 16*240,false);
}


/**
 * @brief MouseActions::MMoveActivate Paints a crossed box mouse cursor to "(de)activate" components.
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveActivate(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Rect, MAx3, MAy3-9, 14, 10);
  Doc->PostPaintEvent (_Line, MAx3, MAy3-9, MAx3+13, MAy3);
  Doc->PostPaintEvent (_Line, MAx3, MAy3, MAx3+13, MAy3-9);
}


/**
 * @brief MouseActions::MMoveOnGrid Paints a grid beside the mouse cursor, put "on grid" mode.
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveOnGrid(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Line, MAx3+10, MAy3+ 3, MAx3+25, MAy3+3);
  Doc->PostPaintEvent (_Line, MAx3+10, MAy3+ 7, MAx3+25, MAy3+7);
  Doc->PostPaintEvent (_Line, MAx3+10, MAy3+11, MAx3+25, MAy3+11);
  Doc->PostPaintEvent (_Line, MAx3+13, MAy3, MAx3+13, MAy3+15);
  Doc->PostPaintEvent (_Line, MAx3+17, MAy3, MAx3+17, MAy3+15);
  Doc->PostPaintEvent (_Line, MAx3+21, MAy3, MAx3+21, MAy3+15);
}


/**
 * @brief MouseActions::MMoveMoveTextB Paints mouse symbol for "move component text" mode.
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveMoveTextB(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Line, MAx3+14, MAy3   , MAx3+16, MAy3);
  Doc->PostPaintEvent (_Line, MAx3+23, MAy3   , MAx3+25, MAy3);
  Doc->PostPaintEvent (_Line, MAx3+13, MAy3   , MAx3+13, MAy3+ 3);
  Doc->PostPaintEvent (_Line, MAx3+13, MAy3+ 7, MAx3+13, MAy3+10);
  Doc->PostPaintEvent (_Line, MAx3+14, MAy3+10, MAx3+16, MAy3+10);
  Doc->PostPaintEvent (_Line, MAx3+23, MAy3+10, MAx3+25, MAy3+10);
  Doc->PostPaintEvent (_Line, MAx3+26, MAy3   , MAx3+26, MAy3+ 3);
  Doc->PostPaintEvent (_Line, MAx3+26, MAy3+ 7, MAx3+26, MAy3+10);
}


/**
 * @brief MouseActions::MMoveMoveText Paint rectangle around component text being mouse moved
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveMoveText(Schematic *Doc, QMouseEvent *Event)
{
  int newX = DOC_X_POS(Event->pos().x());
  int newY = DOC_Y_POS(Event->pos().y());
  MAx1 += newX - MAx3;
  MAy1 += newY - MAy3;
  MAx3  = newX;
  MAy3  = newY;

  Doc->PostPaintEvent (_Rect, MAx1, MAy1, MAx2, MAy2);
}


/**
 * @brief MouseActions::MMoveZoomIn Paints symbol beside the mouse to show the "Zoom in" modus.
 * @param Doc
 * @param Event
 */
void MouseActions::MMoveZoomIn(Schematic *Doc, QMouseEvent *Event)
{
  MAx3  = DOC_X_POS(Event->pos().x());
  MAy3  = DOC_Y_POS(Event->pos().y());

  Doc->PostPaintEvent (_Line, MAx3+14, MAy3   , MAx3+22, MAy3);
  Doc->PostPaintEvent (_Line, MAx3+18, MAy3-4 , MAx3+18, MAy3+4);
  Doc->PostPaintEvent (_Ellipse, MAx3+12, MAy3-6, 13, 13,0,0,false);
  Doc->viewport()->update();
}


// ************************************************************************
// **********                                                    **********
// **********    Functions for serving mouse button clicking     **********
// **********                                                    **********
// ************************************************************************

// Is called from several MousePress functions to show right button menu.
void MouseActions::rightPressMenu(Schematic *Doc, QMouseEvent *Event, float fX, float fY)
{
  MAx1 = int(fX);
  MAy1 = int(fY);
  focusElement = Doc->selectElement(fX, fY, false);

  if(focusElement)  // remove special function (4 least significant bits)
    focusElement->Type &= isSpecialMask;


  // define menu
  ComponentMenu->clear();
  while(true) {
    if(focusElement) {
      focusElement->isSelected = true;
      QAction *editProp = new QAction(QObject::tr("Edit Properties"), QucsMain);
      QucsMain->connect(editProp, SIGNAL(triggered()), SLOT(slotEditElement()));
      ComponentMenu->addAction(editProp);

      if((focusElement->Type & isComponent) == 0) break;
    }
    else {
      ComponentMenu->addAction(QucsMain->symEdit);
      ComponentMenu->addAction(QucsMain->fileSettings);
    }
    if(!QucsMain->moveText->isChecked())
      ComponentMenu->addAction(QucsMain->moveText);
    break;
  }
  while(true) {
    if(focusElement)
      if(focusElement->Type == isGraph) break;
    if(!QucsMain->onGrid->isChecked())
      ComponentMenu->addAction(QucsMain->onGrid);
    ComponentMenu->addAction(QucsMain->editCopy);
    if(!QucsMain->editPaste->isChecked())
      ComponentMenu->addAction(QucsMain->editPaste);
    break;
  }

  while (true) {
    if (focusElement) {
      if (focusElement->Type == isDiagram) {
        QAction *imgExport = new QAction(QObject::tr("Export as image"), QucsMain);
        QucsMain->connect(imgExport, SIGNAL(triggered()), SLOT(slotSaveDiagramToGraphicsFile()));
        ComponentMenu->addAction(imgExport);
      }
    }
    break;
  }

  if(!QucsMain->editDelete->isChecked())
    ComponentMenu->addAction(QucsMain->editDelete);
  if(focusElement) if(focusElement->Type == isMarker) {
    ComponentMenu->addSeparator();
    QString s = QObject::tr("power matching");
    auto m = std::dynamic_pointer_cast<Marker>(focusElement);
    if( m->pGraph->Var == "Sopt" )
      s = QObject::tr("noise matching");

    QAction *powerMatch = new QAction(s, QucsMain);
    QucsMain->connect(powerMatch, SIGNAL(triggered()), SLOT(slotPowerMatching()));
    ComponentMenu->addAction(powerMatch);
    if( m->pGraph->Var.left(2) == "S[" ) {
      QAction *power2Match = new QAction(QObject::tr("2-port matching"), QucsMain);
      QucsMain->connect(power2Match, SIGNAL(triggered()), SLOT(slot2PortMatching()));
      ComponentMenu->addAction(power2Match);
    }
  }
  do {
    if(focusElement) {
      if(focusElement->Type == isDiagram) break;
      if(focusElement->Type == isGraph) {
        ComponentMenu->addAction(QucsMain->graph2csv);
        break;
      }
    }
    ComponentMenu->addSeparator();
    if(focusElement) if(focusElement->Type & isComponent)
      if(!QucsMain->editActivate->isChecked())
        ComponentMenu->addAction(QucsMain->editActivate);
    if(!QucsMain->editRotate->isChecked())
      ComponentMenu->addAction(QucsMain->editRotate);
    if(!QucsMain->editMirror->isChecked())
      ComponentMenu->addAction(QucsMain->editMirror);
    if(!QucsMain->editMirrorY->isChecked())
      ComponentMenu->addAction(QucsMain->editMirrorY);

    // right-click menu to go into hierarchy
    if(focusElement) {
      if(focusElement->Type & isComponent)
        if(std::dynamic_pointer_cast<Component>(focusElement)->obsolete_model_hack() == "Sub")
          if(!QucsMain->intoH->isChecked())
            ComponentMenu->addAction(QucsMain->intoH);
    }
    // right-click menu to pop out of hierarchy
    if(!focusElement)
      if(!QucsMain->popH->isChecked())
        ComponentMenu->addAction(QucsMain->popH);
  } while(false);

  *focusMEvent = *Event;  // remember event for "edit component" action
  ComponentMenu->popup(Event->globalPos());
  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
void MouseActions::MPressLabel(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  int x = int(fX), y = int(fY);
  std::shared_ptr<Wire> pw;
  std::shared_ptr<WireLabel> pl;
  auto pn = Doc->selectedNode(x, y);
  if(!pn) {
    pw = Doc->selectedWire(x, y);
    if(!pw) return;
  }

  QString Name, Value;
  std::shared_ptr<Element> pe;
  // is wire line already labeled ?
  if(pw) pe = Doc->getWireLabel(pw->ports(0));
  else pe = Doc->getWireLabel(pn);
  if(pe) {
    if(pe->Type & isComponent) {
      QMessageBox::information(0, QObject::tr("Info"),
                 QObject::tr("The ground potential cannot be labeled!"));
      return;
    }
    pl = std::dynamic_pointer_cast<Conductor>(pe)->Label;
  }

  LabelDialog *Dia = new LabelDialog(pl, Doc);
  if(Dia->exec() == 0) return;

  Name  = Dia->NodeName->text();
  Value = Dia->InitValue->text();
  delete Dia;

  if(Name.isEmpty() && Value.isEmpty() ) { // if nothing entered, delete name
    if(pe) {
      std::dynamic_pointer_cast<Conductor>(pe)->Label = 0;
    }
    else {
      if(pw) pw->setName("", "");   // delete name of wire
      else pn->setName("", "");
    }
  }
  else {
/*    Name.replace(' ', '_');	// label must not contain spaces
    while(Name.at(0) == '_') Name.remove(0,1);  // must not start with '_'
    if(Name.isEmpty()) return;
*/
    if(pe) {
      std::dynamic_pointer_cast<Conductor>(pe)->Label = 0;
    }

    int xl = x+30;
    int yl = y-30;
    Doc->setOnGrid(xl, yl);
    // set new name
    if(pw) pw->setName(Name, Value, x-pw->x1() + y-pw->y1(), xl, yl);
    else pn->setName(Name, Value, xl, yl);
  }

  Doc->sizeOfAll(Doc->UsedX1, Doc->UsedY1, Doc->UsedX2, Doc->UsedY2);
  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
void MouseActions::MPressSelect(Schematic *Doc, QMouseEvent *Event, float fX, float fY)
{
  bool Ctrl = Event->modifiers().testFlag(Qt::ControlModifier);

  int No=0;
  MAx1 = int(fX);
  MAy1 = int(fY);
  focusElement = Doc->selectElement(fX, fY, Ctrl, &No);
  isMoveEqual = false;   // moving not neccessarily square

  if(focusElement)
    // print define value in hex, see element.h
    qDebug() << "MPressSelect: focusElement->Type" <<  QString("0x%1").arg(focusElement->Type, 0, 16);
  else
    qDebug() << "MPressSelect";

  if(focusElement)
  switch(focusElement->Type)
  {
    case isPaintingResize:  // resize painting ?
      focusElement->Type = isPainting;
      QucsMain->MouseReleaseAction = &MouseActions::MReleaseResizePainting;
      QucsMain->MouseMoveAction = &MouseActions::MMoveResizePainting;
      QucsMain->MousePressAction = 0;
      QucsMain->MouseDoubleClickAction = 0;
      Doc->grabKeyboard();  // no keyboard inputs during move actions
      // Update matching wire label highlighting
      Doc->highlightWireLabels ();
      return;

    case isDiagramResize:  // resize diagram ?
      {
        auto d = std::dynamic_pointer_cast<Diagram>(focusElement);
        if(d->Name.left(4) != "Rect")
          if(d->Name.at(0) != 'T')
            if(d->Name != "Curve")
             /* if(((Diagram*)focusElement)->Name != "Waveac")
            if(((Diagram*)focusElement)->Name != "Phasor")*/
              isMoveEqual = true;  // diagram must be square

        focusElement->Type = isDiagram;
        MAx1 = focusElement->cx();
        MAx2 = focusElement->x2();
        if(d->State & 1) {
          MAx1 += MAx2;
          MAx2 *= -1;
        }
        MAy1 =  focusElement->cy();
        MAy2 = -focusElement->y2();
        if(d->State & 2) {
          MAy1 += MAy2;
          MAy2 *= -1;
        }

        QucsMain->MouseReleaseAction = &MouseActions::MReleaseResizeDiagram;
        QucsMain->MouseMoveAction = &MouseActions::MMoveSelect;
        QucsMain->MousePressAction = 0;
        QucsMain->MouseDoubleClickAction = 0;
        Doc->grabKeyboard(); // no keyboard inputs during move actions
        // Update matching wire label highlighting
        Doc->highlightWireLabels ();
      }
      return;

    case isDiagramHScroll:  // scroll in tabular ?
      MAy1 = MAx1;
      // fall through
    case isDiagramVScroll:
      {
        focusElement->Type = isDiagram;

        No = std::dynamic_pointer_cast<TabDiagram>(focusElement)->scroll(MAy1);

        switch(No)
        {
          case 1:
            Doc->setChanged(true, true, 'm'); // 'm' = only the first time
            break;
          case 2:  // move scroll bar with mouse cursor
            QucsMain->MouseMoveAction = &MouseActions::MMoveScrollBar;
            QucsMain->MousePressAction = 0;
            QucsMain->MouseDoubleClickAction = 0;
            Doc->grabKeyboard();  // no keyboard inputs during move actions

            // Remember inital scroll bar position.
            MAx2 = int(std::dynamic_pointer_cast<TabDiagram>(focusElement)->xAxis.limit_min);
            // Update matching wire label highlighting
            Doc->highlightWireLabels ();
            return;
        }
        // Update matching wire label highlighting
        Doc->highlightWireLabels ();
        Doc->viewport()->update();
        drawn = false;
      }
      return;

    case isComponentText:  // property text of component ?
      focusElement->Type &= (~isComponentText) | isComponent;

      MAx3 = No;
      QucsMain->slotApplyCompText();
      // Update matching wire label highlighting
      Doc->highlightWireLabels ();
      return;

    case isNode:
      if (QucsSettings.NodeWiring)
      {
        MAx1 = 0;   // paint wire corner first up, then left/right
        MAx3 = focusElement->cx();  // works even if node is not on grid
        MAy3 = focusElement->cy();
        QucsMain->MouseMoveAction = &MouseActions::MMoveWire2;
        QucsMain->MousePressAction = &MouseActions::MPressWire2;
        QucsMain->MouseReleaseAction = 0; // if function is called from elsewhere
        QucsMain->MouseDoubleClickAction = 0;

        formerAction = QucsMain->select; // to restore action afterwards
        QucsMain->activeAction = QucsMain->insWire;

        QucsMain->select->blockSignals(true);
        QucsMain->select->setChecked(false);
        QucsMain->select->blockSignals(false);

        QucsMain->insWire->blockSignals(true);
        QucsMain->insWire->setChecked(true);
        QucsMain->insWire->blockSignals(false);
        // Update matching wire label highlighting
        Doc->highlightWireLabels ();
        return;
      }
  }

  QucsMain->MousePressAction = 0;
  QucsMain->MouseDoubleClickAction = 0;
  Doc->grabKeyboard();  // no keyboard inputs during move actions
  Doc->viewport()->update();
  drawn = false;

  if(focusElement == 0) {
    MAx2 = 0;  // if not clicking on an element => open a rectangle
    MAy2 = 0;
    QucsMain->MouseReleaseAction = &MouseActions::MReleaseSelect2;
    QucsMain->MouseMoveAction = &MouseActions::MMoveSelect;
  }
  else
  {
    // element could be moved
    if(!Ctrl)
    {
      if(!focusElement->isSelected)// Don't move selected elements if clicked
        Doc->deselectElements(focusElement); // element was not selected.
      focusElement->isSelected = true;
    }
    Doc->setOnGrid(MAx1, MAy1);
    QucsMain->MouseMoveAction = &MouseActions::MMoveMoving;
  }
  // Update matching wire label highlighting
  Doc->highlightWireLabels ();
}

// -----------------------------------------------------------
void MouseActions::MPressDelete(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  auto pe = Doc->selectElement(fX, fY, false);
  if(pe)
  {
    pe->isSelected = true;
    Doc->deleteElements();

    Doc->sizeOfAll(Doc->UsedX1, Doc->UsedY1, Doc->UsedX2, Doc->UsedY2);
    Doc->viewport()->update();
    drawn = false;
  }
}

// -----------------------------------------------------------
void MouseActions::MPressActivate(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  MAx1 = int(fX);
  MAy1 = int(fY);
  if(!Doc->activateSpecifiedComponent(MAx1, MAy1)) {
//    if(Event->button() != Qt::LeftButton) return;
    MAx2 = 0;  // if not clicking on a component => open a rectangle
    MAy2 = 0;
    QucsMain->MousePressAction = 0;
    QucsMain->MouseReleaseAction = &MouseActions::MReleaseActivate;
    QucsMain->MouseMoveAction = &MouseActions::MMoveSelect;
  }
  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
void MouseActions::MPressMirrorX(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  // no use in mirroring wires or diagrams
  auto c = Doc->selectedComponent(int(fX), int(fY));
  if (c) {
    if(c->Ports.size() < 1) return;  // only mirror components with ports
    c->mirrorX();
    Doc->setCompPorts(c);
  }
  else {
    Painting *p = Doc->selectedPainting(fX, fY);
    if(p == 0) return;
    p->mirrorX();
  }

  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
void MouseActions::MPressMirrorY(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  // no use in mirroring wires or diagrams
  auto c = Doc->selectedComponent(int(fX), int(fY));
  if(c) {
    if(c->Ports.size() < 1) return;  // only mirror components with ports
    c->mirrorY();
    Doc->setCompPorts(c);
  }
  else {
    Painting *p = Doc->selectedPainting(fX, fY);
    if(p == 0) return;
    p->mirrorY();
  }

  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
void MouseActions::MPressRotate(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  auto e = Doc->selectElement(int(fX), int(fY), false);
  if(e == 0) return;
  e->Type &= isSpecialMask;  // remove special functions


  std::shared_ptr<WireLabel> pl;
  int x1, y1, x2, y2;
//  e->isSelected = false;
  switch(e->Type) {
    case isComponent:
    case isAnalogComponent:
    case isDigitalComponent:
      {
        auto c = std::dynamic_pointer_cast<Component>(e);
        if(c->Ports.size() < 1)
          break;  // do not rotate components without ports
        c->rotate();
        Doc->setCompPorts(c);
        // enlarge viewarea if component lies outside the view
        c->entireBounds(x1,y1,x2,y2, Doc->textCorr());
        Doc->enlargeView(x1, y1, x2, y2);
      }
      break;

    case isWire:
      {
        auto ew = std::dynamic_pointer_cast<Wire>(e);
        pl = ew->Label;
        ew->Label = 0;    // prevent label to be deleted
        auto pe_iter = Doc->Wires->find(ew.get()); // Use iterator type from list
        assert(pe_iter != Doc->Wires->end());
        WireList::holder eh(pe_iter.ref()); // Assuming ref() gives a suitable type for holder
        Doc->deleteWire(pe_iter);
        eh->Label = pl;
        eh->rotate();
        int eh_x1_val = eh->x1();
        int eh_y1_val = eh->y1();
        Doc->setOnGrid(eh_x1_val, eh_y1_val);
        int eh_x2_val = eh->x2();
        int eh_y2_val = eh->y2();
        Doc->setOnGrid(eh_x2_val, eh_y2_val);
        if (pl) {
          int pl_cx_val = pl->cx();
          int pl_cy_val = pl->cy();
          Doc->setOnGrid(pl_cx_val, pl_cy_val);
        }
        Doc->insertWire(eh);
        if (Doc->Wires->find(eh.get()) != Doc->Wires->end())
          Doc->enlargeView(eh->x1(), eh->y1(), eh->x2(), eh->y2());
      }
      break;

    case isPainting:
      {
        auto ep = std::dynamic_pointer_cast<Painting>(e);
        ep->rotate();
        // enlarge viewarea if component lies outside the view
        ep->Bounding(x1,y1,x2,y2);
        Doc->enlargeView(x1, y1, x2, y2);
      }
      break;

    default:
      return;
  }
  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
// insert component, diagram, painting into schematic ?!
void MouseActions::MPressElement(Schematic *Doc, QMouseEvent *Event, float, float)
{
  if(selElem == 0) return;
  //QPainter painter(Doc->viewport());
  //setPainter(Doc, &painter);


  int x1, y1, x2, y2, rot;
  if(selElem->Type & isComponent) {
    auto Comp = std::dynamic_pointer_cast<Component>(selElem);
//    qDebug() << "+-+ got to switch:" << Comp->Name;
    QString entryName = Comp->name();

    switch(Event->button()) {
      case Qt::LeftButton :
	// left mouse button inserts component into the schematic
	// give the component a pointer to the schematic it's a
	// part of
	Comp->setSchematic (Doc);
	Comp->textSize(x1, y1);
	Doc->insertComponent(Comp);
	Comp->textSize(x2, y2);
	if(Comp->tx() < Comp->x1()){
	  Comp->set_qucs_text_position(Comp->tx() - x2 - x1, Comp->ty());
	}else{
	}

    // Note: insertCopmponents does increment  name1 -> name2
//    qDebug() << "  +-+ got to insert:" << Comp->Name;

	// enlarge viewarea if component lies outside the view
	Comp->entireBounds(x1,y1,x2,y2, Doc->textCorr());
	Doc->enlargeView(x1, y1, x2, y2);

	drawn = false;
	Doc->viewport()->update();
	Doc->setChanged(true, true);
	rot = Comp->rotated;

    // handle static and dynamic components
//    QucsApp::CompChoose;
        if (Module::vaComponents.contains(entryName)){
          QString filename = Module::vaComponents[entryName];
//      qDebug() << "   ===+ recast";
          Comp.reset(dynamic_cast<Component *>(std::dynamic_pointer_cast<vacomponent>(Comp)->newOne(filename))); //va component
          qDebug() << "   => recast = Comp;" << Comp->name() << "filename: " << filename;
        }
        else {
          Comp.reset(Comp->newOne()); // static component is used, so create a new one
        }
	rot -= Comp->rotated;
	rot &= 3;
	while(rot--) Comp->rotate(); // keep last rotation for single component
	break;

      case Qt::RightButton :  // right mouse button rotates the component
        if(Comp->Ports.size() == 0)
	  break;  // do not rotate components without ports
	Comp->paintScheme(Doc); // erase old component scheme
	Comp->rotate();
	Comp->paintScheme(Doc); // paint new component scheme
	break;

      default: ;   // avoids compiler warnings
    }
//    qDebug() << "   => selElem = Comp;" << Comp->Name;
    // comp it geting empty
    selElem = Comp;
    return;

  }  // of "if(isComponent)"
  else if(selElem->Type == isDiagram) {
    if(Event->button() != Qt::LeftButton) return;

    auto Diag = std::dynamic_pointer_cast<Diagram>(selElem);
    QFileInfo Info(Doc->DocName);
    // dialog is Qt::WDestructiveClose !!!
    DiagramDialog *dia =
       new DiagramDialog(Diag.get(), Doc);
    if(dia->exec() == QDialog::Rejected) {  // don't insert if dialog canceled
      Doc->viewport()->update();
      drawn = false;
      return;
    }

    Doc->Diagrams->append(Diag);
    Doc->enlargeView(Diag->cx(), Diag->cy()-Diag->y2(), Diag->cx()+Diag->x2(), Diag->cy());
    Doc->setChanged(true, true);   // document has been changed

    Doc->viewport()->repaint();
    Diag.reset(Diag->newOne()); // the component is used, so create a new one
    Diag->paintScheme(Doc);
    selElem = Diag;
    return;
  }  // of "if(isDiagram)"


  // ***********  it is a painting !!!
  auto pp = std::dynamic_pointer_cast<Painting>(selElem);
  if(pp->MousePressing()) {
    Doc->Paintings->append(pp);
    pp->Bounding(x1,y1,x2,y2);
    //Doc->enlargeView(x1, y1, x2, y2);
    selElem.reset(pp->newOne());

    Doc->viewport()->update();
    Doc->setChanged(true, true);

    MMoveElement(Doc, Event);  // needed before next mouse pressing
    drawn = false;
  }
}


/**
 * @brief MouseActions::MPressWire1 Is called if starting point of wire is pressed
 * @param Doc
 * @param fX
 * @param fY
 */
void MouseActions::MPressWire1(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  //Doc->PostPaintEvent (_DotLine);
  //Doc->PostPaintEvent (_NotRop);
  //if(drawn) {
#if 0  //ALYS - it draws some garbage, not deleted because of possible questions
	Doc->PostPaintEvent (_Line, 0, MAy3, MAx2, MAy3); // erase old mouse cross
    Doc->PostPaintEvent (_Line, MAx3, 0, MAx3, MAy2);
#endif
  //}
  //drawn = false;

  MAx1 = 0;   // paint wire corner first up, then left/right
  MAx3 = int(fX);
  MAy3 = int(fY);
  Doc->setOnGrid(MAx3, MAy3);

//ALYS - draw aiming cross
  paintAim(Doc,MAx3, MAy3);
//#######################

  formerAction = 0; // keep wire action active after first wire finished
  QucsMain->MouseMoveAction = &MouseActions::MMoveWire2;
  QucsMain->MousePressAction = &MouseActions::MPressWire2;
  // Double-click action is set in "MMoveWire2" to not initiate it
  // during "Wire1" actions.
  Doc->viewport()->update();
}


/**
 * @brief MouseActions::MPressWire2 Is called if ending point of wire is pressed
 * @param Doc
 * @param Event
 * @param fX
 * @param fY
 */
void MouseActions::MPressWire2(Schematic *Doc, QMouseEvent *Event, float fX, float fY)
{

  int set1 = 0, set2 = 0;
  switch(Event->button()) {
  case Qt::LeftButton :
    if(MAx1 == 0) { // which wire direction first ?
      if(MAy2 != MAy3)
        set1 = Doc->insertWire(WireList::holder(new Wire(MAx3, MAy3, MAx3, MAy2)));
      if(MAx2 != MAx3) {
        set2 = set1;
        set1 = Doc->insertWire(WireList::holder(new Wire(MAx3, MAy2, MAx2, MAy2)));
      }
    }
    else {
      if(MAx2 != MAx3)
        set1 = Doc->insertWire(WireList::holder(new Wire(MAx3, MAy3, MAx2, MAy3)));
      if(MAy2 != MAy3) {
        set2 = set1;
        set1 = Doc->insertWire(WireList::holder(new Wire(MAx2, MAy3, MAx2, MAy2)));
      }
    }

    if(set1 & 2) {
      // if last port is connected, then...
      if(formerAction) {
        // ...restore old action
        QucsMain->select->setChecked(true);
      }
      else {
        // ...start a new wire
        QucsMain->MouseMoveAction = &MouseActions::MMoveWire1;
        QucsMain->MousePressAction = &MouseActions::MPressWire1;
        QucsMain->MouseDoubleClickAction = 0;
      }
    }

    //ALYS: excessive update. end of function does it.
	//Doc->viewport()->update();

	drawn = false;
    if(set1 | set2) Doc->setChanged(true, true);
    MAx3 = MAx2;
    MAy3 = MAy2;
    break;

   /// \todo document right mouse button changes the wire corner
  case Qt::RightButton :

#if 0
	//ALYS - old code preserved because isn't clear - what it was???
	//looks like deletion via painting.
	//i'll delete it after possible clarification from team
	if(MAx1 == 0) {
      Doc->PostPaintEvent (_Line, MAx3, MAy3, MAx3, MAy2); // erase old
      Doc->PostPaintEvent (_Line, MAx3, MAy2, MAx2, MAy2); // erase old
    }
    else {
      Doc->PostPaintEvent (_Line, MAx3, MAy3, MAx2, MAy3); // erase old
      Doc->PostPaintEvent (_Line, MAx2, MAy3, MAx2, MAy2); // erase old
    }
#endif

    MAx2  = int(fX);
    MAy2  = int(fY);
    Doc->setOnGrid(MAx2, MAy2);

    MAx1 ^= 1;    // change the painting direction of wire corner
	if(MAx1 == 0) {
		paintGhostLineV(Doc,MAx3,MAy3,MAy2);
		paintGhostLineH(Doc,MAx3,MAy2,MAx2);
    }
    else {
		paintGhostLineH(Doc,MAx3,MAy3,MAx2);
		paintGhostLineV(Doc,MAx2,MAy3,MAy2);
    }
    break;

  default: ;    // avoids compiler warnings
  }

  paintAim(Doc,MAx2,MAy2); //ALYS - added missed aiming cross
  Doc->viewport()->update();
}

// -----------------------------------------------------------
// Is called for setting a marker on a diagram's graph
void MouseActions::MPressMarker(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  MAx1 = int(fX);
  MAy1 = int(fY);
  Marker *pm = Doc->setMarker(MAx1, MAy1);

  if(pm) {
    assert(pm->diag());
    int x0 = pm->diag()->cx();
    int y0 = pm->diag()->cy();
    Doc->enlargeView(x0+pm->x1(), y0-pm->y1()-pm->y2(), x0+pm->x1()+pm->x2(), y0-pm->y1());
  }
  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
void MouseActions::MPressOnGrid(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  auto pe = Doc->selectElement(fX, fY, false);
  if(pe)
  {
    pe->Type &= isSpecialMask;  // remove special functions (4 lowest bits)

    // onGrid is toggle action -> no other element can be selected
    pe->isSelected = true;
    Doc->elementsOnGrid();

    Doc->sizeOfAll(Doc->UsedX1, Doc->UsedY1, Doc->UsedX2, Doc->UsedY2);
    // Update matching wire label highlighting
    Doc->highlightWireLabels ();
    Doc->viewport()->update();
    drawn = false;
  }

}

// -----------------------------------------------------------
void MouseActions::MPressMoveText(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  MAx1 = int(fX);
  MAy1 = int(fY);
  focusElement = Doc->selectCompText(MAx1, MAy1, MAx2, MAy2);

  if(focusElement) {
    MAx3 = MAx1;
    MAy3 = MAy1;
    auto c = std::dynamic_pointer_cast<Component>(focusElement);
    MAx1 = c->cx() + c->tx();
    MAy1 = c->cy() + c->ty();
    Doc->viewport()->update();
    drawn = false;
    QucsMain->MouseMoveAction = &MouseActions::MMoveMoveText;
    QucsMain->MouseReleaseAction = &MouseActions::MReleaseMoveText;
    Doc->grabKeyboard();  // no keyboard inputs during move actions
  }
}

// -----------------------------------------------------------
void MouseActions::MPressZoomIn(Schematic *Doc, QMouseEvent*, float fX, float fY)
{
  qDebug() << "zoom into box";
  MAx1 = int(fX);
  MAy1 = int(fY);
  MAx2 = 0;  // rectangle size
  MAy2 = 0;

  QucsMain->MouseMoveAction = &MouseActions::MMoveSelect;
  QucsMain->MouseReleaseAction = &MouseActions::MReleaseZoomIn;
  Doc->grabKeyboard();  // no keyboard inputs during move actions
  Doc->viewport()->update();
  drawn = false;
}


// ***********************************************************************
// **********                                                   **********
// **********    Functions for serving mouse button releasing   **********
// **********                                                   **********
// ***********************************************************************
void MouseActions::MReleaseSelect(Schematic *Doc, QMouseEvent *Event)
{
  bool ctrl = Event->modifiers().testFlag(Qt::ControlModifier);

  if(!ctrl) Doc->deselectElements(focusElement);

  if(focusElement)  if(Event->button() == Qt::LeftButton)
    if(focusElement->Type == isWire) {
      auto w = std::dynamic_pointer_cast<Wire>(focusElement);
      Doc->selectWireLine(focusElement, w->ports(0), ctrl);
      Doc->selectWireLine(focusElement, w->ports(1), ctrl);
    }

  Doc->releaseKeyboard();  // allow keyboard inputs again
  QucsMain->MousePressAction = &MouseActions::MPressSelect;
  QucsMain->MouseReleaseAction = &MouseActions::MReleaseSelect;
  QucsMain->MouseDoubleClickAction = &MouseActions::MDoubleClickSelect;
  QucsMain->MouseMoveAction = 0;   // no element moving
  Doc->highlightWireLabels ();
  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
// Is called after the rectangle for selection is released.
void MouseActions::MReleaseSelect2(Schematic *Doc, QMouseEvent *Event)
{
  if(Event->button() != Qt::LeftButton) return;

  bool Ctrl = Event->modifiers().testFlag(Qt::ControlModifier);

  // selects all elements within the rectangle
  Doc->selectElements(MAx1, MAy1, MAx1+MAx2, MAy1+MAy2, Ctrl);

  Doc->releaseKeyboard();  // allow keyboard inputs again
  QucsMain->MouseMoveAction = 0;
  QucsMain->MousePressAction = &MouseActions::MPressSelect;
  QucsMain->MouseReleaseAction = &MouseActions::MReleaseSelect;
  QucsMain->MouseDoubleClickAction = &MouseActions::MDoubleClickSelect;
  Doc->highlightWireLabels ();
  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
void MouseActions::MReleaseActivate(Schematic *Doc, QMouseEvent *Event)
{
  if(Event->button() != Qt::LeftButton) return;

  // activates all components within the rectangle
  Doc->activateCompsWithinRect(MAx1, MAy1, MAx1+MAx2, MAy1+MAy2);

  QucsMain->MouseMoveAction = &MouseActions::MMoveActivate;
  QucsMain->MousePressAction = &MouseActions::MPressActivate;
  QucsMain->MouseReleaseAction = 0;
  QucsMain->MouseDoubleClickAction = 0;
  Doc->highlightWireLabels ();
  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
// Is called after moving selected elements.
void MouseActions::MReleaseMoving(Schematic *Doc, QMouseEvent*)
{
  // Allow all mouse buttons, because for others than the left one,
  // a menu has already created.
  endElementMoving(Doc, movingElements);
  Doc->releaseKeyboard();  // allow keyboard inputs again

  QucsMain->MouseMoveAction = 0;
  QucsMain->MousePressAction = &MouseActions::MPressSelect;
  QucsMain->MouseReleaseAction = &MouseActions::MReleaseSelect;
  QucsMain->MouseDoubleClickAction = &MouseActions::MDoubleClickSelect;
}

// -----------------------------------------------------------
void MouseActions::MReleaseResizeDiagram(Schematic *Doc, QMouseEvent *Event)
{
  if(Event->button() != Qt::LeftButton) return;

  int current_cx_resize = focusElement->cx();
  int current_cy_resize = focusElement->cy();
  if(MAx2 < 0) {    // resize diagram
    if(MAx2 > -10) MAx2 = -10;   // not smaller than 10 pixels
    focusElement->set_x2(-MAx2);
    focusElement->set_cx(MAx1+MAx2);
  }
  else {
    if(MAx2 < 10) MAx2 = 10;
    focusElement->set_x2(MAx2);
    focusElement->set_cx(MAx1);
  }
  if(MAy2 < 0) {
    if(MAy2 > -10) MAy2 = -10;
    focusElement->set_y2(-MAy2);
    focusElement->set_cy(MAy1);
  }
  else {
    if(MAy2 < 10) MAy2 = 10;
    focusElement->set_y2(MAy2);
    focusElement->set_cy(MAy1+MAy2);
  }
  MAx3 = current_cx_resize - focusElement->cx();
  MAy3 = current_cy_resize - focusElement->cy();

  auto pd = std::dynamic_pointer_cast<Diagram>(focusElement);
  pd->updateGraphData();
  for(auto pg = pd->Graphs.begin(); pg != pd->Graphs.end(); ++pg)
    for (auto pm = pg->Markers.begin(); pm != pg->Markers.end(); ++pm) {
      pm->set_x1(pm->x1() + MAx3);      // correct changes due to move of diagram corner
      pm->set_y1(pm->y1() + MAy3);
    }

  int x1, x2, y1, y2;
  pd->Bounding(x1, x2, y1, y2);
  Doc->enlargeView(x1, x2, y1, y2);

  QucsMain->MouseMoveAction = 0;
  QucsMain->MousePressAction = &MouseActions::MPressSelect;
  QucsMain->MouseReleaseAction = &MouseActions::MReleaseSelect;
  QucsMain->MouseDoubleClickAction = &MouseActions::MDoubleClickSelect;
  Doc->releaseKeyboard();  // allow keyboard inputs again

  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
void MouseActions::MReleaseResizePainting(Schematic *Doc, QMouseEvent *Event)
{
  if(Event->button() != Qt::LeftButton) return;

  QucsMain->MouseMoveAction = 0;
  QucsMain->MousePressAction = &MouseActions::MPressSelect;
  QucsMain->MouseReleaseAction = &MouseActions::MReleaseSelect;
  QucsMain->MouseDoubleClickAction = &MouseActions::MDoubleClickSelect;
  Doc->releaseKeyboard();  // allow keyboard inputs again

  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
void MouseActions::paintElementsScheme(Schematic *p)
{
  for(auto pe = movingElements.begin(); pe != movingElements.end(); ++pe) {
    pe->paintScheme(p);
  }
}

// -----------------------------------------------------------
void MouseActions::moveElements(Schematic *Doc, int& x1, int& y1)
{
  Doc->setOnGrid(x1, y1);

  for(auto pe = movingElements.begin(); pe != movingElements.end(); ++pe) {
    if(pe->Type & isLabel) {
      pe->set_cx(pe->cx() + x1); pe->set_x1(pe->x1() + x1);
      pe->set_cy(pe->cy() + y1); pe->set_y1(pe->y1() + y1);
    }
    else
      pe->setCenter(x1, y1, true);
  }
}

// -----------------------------------------------------------
void MouseActions::rotateElements(Schematic *Doc, int& x1, int& y1)
{
  int x2, y2;
  Doc->setOnGrid(x1, y1);

  for(auto pe = movingElements.begin(); pe != movingElements.end(); ++pe) {
    switch(pe->Type) {
    case isComponent:
    case isAnalogComponent:
    case isDigitalComponent:
      ((Component*)pe.operator->())->rotate(); // rotate !before! rotating the center
      x2 = x1 - pe->cx();
      pe->setCenter(pe->cy() - y1 + x1, x2 + y1);
      break;
    case isWire:
      {
        int temp_x1 = pe->x1();
        pe->set_x1(pe->y1() - y1 + x1);
        pe->set_y1(x1 - temp_x1 + y1);
        int temp_x2 = pe->x2();
        pe->set_x2(pe->y2() - y1 + x1);
        pe->set_y2(x1 - temp_x2 + y1);
      }
      break;
    case isPainting:
      ((Painting*)pe.operator->())->rotate(); // rotate !before! rotating the center
      ((Painting*)pe.operator->())->getCenter(x2, y2);
      pe->setCenter(y2 - y1 + x1, x1 - x2 + y1);
          break;
    default:
      x2 = x1 - pe->cx();
      pe->setCenter(pe->cy() - y1 + x1, x2 + y1);
      break;
    }
  }
}

// -----------------------------------------------------------
void MouseActions::MReleasePaste(Schematic *Doc, QMouseEvent *Event)
{
  int x1_val, y1_val, x2_val, y2_val, rot_val; // Use distinct names
  QFileInfo Info(Doc->DocName);
  //QPainter painter(Doc->viewport());

  switch(Event->button()) {
  case Qt::LeftButton :
    // insert all moved elements into document
    for(auto pe = movingElements.begin(); pe != movingElements.end(); ++pe) {
      pe->isSelected = false;
      switch(pe->Type) {
	case isWire:
          {
            auto pw = std::dynamic_pointer_cast<Wire>(pe.ref());
            if (pe->x1() == pe->x2() && pe->y1() == pe->y2())  break;
            Doc->insertWire(pw);
            if (Doc->Wires->find(pw.get()) != Doc->Wires->end())
              Doc->enlargeView(pe->x1(), pe->y1(), pe->x2(), pe->y2());
          }
	  break;
	case isDiagram:
          {
            auto pd = std::dynamic_pointer_cast<Diagram>(pe.ref());
            Doc->Diagrams->append(pd);
            pd->loadGraphData(Info.path() + QDir::separator() + Doc->DataSet);
            Doc->enlargeView(pe->cx(), pe->cy()-pe->y2(), pe->cx()+pe->x2(), pe->cy());
          }
	  break;
	case isPainting:
          {
            auto pp = std::dynamic_pointer_cast<Painting>(pe.ref());
            Doc->Paintings->append(pp);
            pp->Bounding(x1_val,y1_val,x2_val,y2_val); // Use distinct names
            Doc->enlargeView(x1_val, y1_val, x2_val, y2_val);
          }
	  break;
	case isMovingLabel:
          {
            auto pwl = std::dynamic_pointer_cast<WireLabel>(pe.ref());
            pwl->Type = isNodeLabel;
            Doc->placeNodeLabel(pwl);
          }
	  break;
	case isComponent:
	case isAnalogComponent:
	case isDigitalComponent:
          {
            auto pc = std::dynamic_pointer_cast<Component>(pe.ref());
            Doc->insertComponent(pc);
            pc->entireBounds(x1_val, y1_val, x2_val, y2_val, Doc->textCorr()); // Use distinct names
            Doc->enlargeView(x1_val, y1_val, x2_val, y2_val);
          }
	  break;
      }
    }

    pasteElements(Doc);
    // keep rotation sticky for pasted elements
    rot_val = movingRotated; // Use distinct name
    x1_val = y1_val = 0;
    while(rot_val--) rotateElements(Doc,x1_val,y1_val);

    QucsMain->MouseMoveAction = &MouseActions::MMovePaste;
    QucsMain->MousePressAction = 0;
    QucsMain->MouseReleaseAction = 0;
    QucsMain->MouseDoubleClickAction = 0;

    drawn = false;
    Doc->viewport()->update();
    Doc->setChanged(true, true);
    break;

  // ............................................................
  case Qt::RightButton :  // right button rotates the elements
    //setPainter(Doc, &painter);

    if(drawn) // erase old scheme
      paintElementsScheme(Doc);
    drawn = true;

    x1_val = DOC_X_POS(Event->pos().x()); // Use distinct name
    y1_val = DOC_Y_POS(Event->pos().y()); // Use distinct name
    rotateElements(Doc,x1_val,y1_val);
    paintElementsScheme(Doc);
    // save rotation
    movingRotated++;
    movingRotated &= 3;
    break;

  default: ;    // avoids compiler warnings
  }
}

// -----------------------------------------------------------
void MouseActions::MReleaseMoveText(Schematic *Doc, QMouseEvent *Event)
{
  if(Event->button() != Qt::LeftButton) return;

  QucsMain->MouseMoveAction = &MouseActions::MMoveMoveTextB;
  QucsMain->MouseReleaseAction = 0;
  Doc->releaseKeyboard();  // allow keyboard inputs again

  auto c = std::dynamic_pointer_cast<Component>(focusElement);
  c->set_qucs_text_position(MAx1 - c->cx(), MAy1 - c->cy());
  Doc->viewport()->update();
  drawn = false;
  Doc->setChanged(true, true);
}

// -----------------------------------------------------------
void MouseActions::MReleaseZoomIn(Schematic *Doc, QMouseEvent *Event)
{
  if(Event->button() != Qt::LeftButton) return;

  MAx1 = Event->pos().x();
  MAy1 = Event->pos().y();
  float DX = float(MAx2);
  float DY = float(MAy2);

  if((Doc->Scale * DX) < 6.0) {
    // a simple click zooms by constant factor
    Doc->zoom(1.5, Event->pos() - QPoint(Doc->contentsX (), Doc->contentsY ()));
  } else {
    float initialScale = Doc->Scale;
    float xShift = 0;
    float yShift = 0;
    float xScale = float(Doc->visibleWidth())  / std::abs(DX);
    float yScale = float(Doc->visibleHeight()) / std::abs(DY);
    float scale = qMin(xScale, yScale)/initialScale;
    scale = Doc->zoom(scale, QPoint(0, 0))/initialScale;

    xShift = scale * (MAx1 - 0.5*DX);
    yShift = scale * (MAy1 - 0.5*DY);

    xShift -= (0.5*Doc->visibleWidth() + Doc->contentsX());
    yShift -= (0.5*Doc->visibleHeight() + Doc->contentsY());
    Doc->scrollBy(xShift, yShift);
  }

  QucsMain->MouseMoveAction = &MouseActions::MMoveZoomIn;
  QucsMain->MouseReleaseAction = 0;
  Doc->releaseKeyboard();  // allow keyboard inputs again
}


// ***********************************************************************
// **********                                                   **********
// **********    Functions for mouse button double clicking     **********
// **********                                                   **********
// ***********************************************************************
void MouseActions::editElement(Schematic *Doc, QMouseEvent *Event)
{
//    qDebug() << "+double click, editElement";

  if(focusElement == 0) return;

//  qDebug() << "+focusElement->Type" << focusElement->Type;

  int x1_val, y1_val, x2_val, y2_val; // Use distinct names

  QFileInfo Info(Doc->DocName);
  float fX = DOC_X_FPOS, fY = DOC_Y_FPOS;

  switch(focusElement->Type) {
    case isComponent:
    case isAnalogComponent:
    case isDigitalComponent:
      {
         auto c = std::dynamic_pointer_cast<Component>(focusElement);
//         qDebug() << "cast focusElement into" << c->Name;
         if(c->obsolete_model_hack() == "GND") { // BUG
	   return;
	 }else if(c->obsolete_model_hack() == "SPICE") { // BUG. use cast
           SpiceDialog *sd = new SpiceDialog(App, std::dynamic_pointer_cast<SpiceFile>(c), Doc);
           if(sd->exec() != 1) break;   // dialog is WDestructiveClose
         } else if(c->obsolete_model_hack() == ".Opt") { // BUG again...
           OptimizeDialog *od = new OptimizeDialog(std::dynamic_pointer_cast<Optimize_Sim>(c), Doc);
           if(od->exec() != 1) break;   // dialog is WDestructiveClose
         } else {
           ComponentDialog * cd = new ComponentDialog(c, Doc);
           if(cd->exec() != 1) break;   // dialog is WDestructiveClose

           auto cp = Doc->Components->find(c.get());
           assert(cp != Doc->Components->end());
           ComponentList::holder ch(cp.ref());
           Doc->Components->erase(cp);
           Doc->setComponentNumber(ch); // for ports/power sources
           Doc->Components->append(ch);
         }

         Doc->setChanged(true, true);
         c->entireBounds(x1_val,y1_val,x2_val,y2_val, Doc->textCorr()); // Use distinct names
         Doc->enlargeView(x1_val,y1_val,x2_val,y2_val);
       }
       break;

    case isDiagram :
       {
         auto dia = std::dynamic_pointer_cast<Diagram>(focusElement);
         if(dia->Name.at(0) == 'T') { // don't open dialog on scrollbar
           if(dia->Name == "Time") {
           if(dia->cy() < int(fY)) {
               if(std::dynamic_pointer_cast<TimingDiagram>(focusElement)->scroll(MAx1))
	         Doc->setChanged(true, true, 'm'); // 'm' = only the first time
	       break;
             }
	   }
           else {
             if(dia->cx() > int(fX)) {
               if(std::dynamic_pointer_cast<TabDiagram>(focusElement)->scroll(MAy1))
	         Doc->setChanged(true, true, 'm'); // 'm' = only the first time
	       break;
             }
	   }
	 }

         DiagramDialog *ddia = new DiagramDialog(dia.get(), Doc);
         if(ddia->exec() != QDialog::Rejected)   // is WDestructiveClose
           Doc->setChanged(true, true);

	 dia->Bounding(x1_val, x2_val, y1_val, y2_val); // Use distinct names
	 Doc->enlargeView(x1_val, x2_val, y1_val, y2_val);
       }
       break;

    case isGraph :
         {
           auto pg = std::dynamic_pointer_cast<Graph>(focusElement);
           // searching diagram for this graph
           auto dia = Doc->Diagrams->end();
           bool found = false;
           for( ; dia != Doc->Diagrams->begin() && !found; ) {
             --dia;
             found = (dia->Graphs.find(pg.get()) != dia->Graphs.end());
           }
           if(!found) break;

           DiagramDialog *ddia = new DiagramDialog(dia.operator->(), Doc, pg.get());
           if(ddia->exec() != QDialog::Rejected)   // is WDestructiveClose
             Doc->setChanged(true, true);
           break;
         }

    case isWire:
         MPressLabel(Doc, Event, fX, fY);
         break;

    case isNodeLabel:
    case isHWireLabel:
    case isVWireLabel:
         editLabel(Doc, std::dynamic_pointer_cast<WireLabel>(focusElement));
         // update highlighting, labels may have changed
         Doc->highlightWireLabels ();
         break;

    case isPainting:
         if(std::dynamic_pointer_cast<Painting>(focusElement)->Dialog())
           Doc->setChanged(true, true);
         break;

    case isMarker:
         {
           MarkerDialog *mdia = new MarkerDialog(std::dynamic_pointer_cast<Marker>(focusElement).get(), Doc);
           if(mdia->exec() > 1)
             Doc->setChanged(true, true);
         }
         break;
  }

  // Very strange: Now an open VHDL editor gets all the keyboard input !?!
  // I don't know why it only happens here, nor am I sure whether it only
  // happens here. Anyway, I hope the best and give the focus back to the
  // current document.
  Doc->setFocus();

  Doc->viewport()->update();
  drawn = false;
}

// -----------------------------------------------------------
void MouseActions::MDoubleClickSelect(Schematic *Doc, QMouseEvent *Event)
{
  Doc->releaseKeyboard();  // allow keyboard inputs again
  QucsMain->editText->setHidden(true);
  editElement(Doc, Event);
}


/**
 * @brief MouseActions::MDoubleClickWire2  Double click terminates wire insertion.
 * @param Doc
 * @param Event
 */
void MouseActions::MDoubleClickWire2(Schematic *Doc, QMouseEvent *Event)
{
  MPressWire2(Doc, Event, DOC_X_FPOS, DOC_Y_FPOS);

  if(formerAction)
    QucsMain->select->setChecked(true);  // restore old action
  else {
    QucsMain->MouseMoveAction = &MouseActions::MMoveWire1;
    QucsMain->MousePressAction = &MouseActions::MPressWire1;
    QucsMain->MouseDoubleClickAction = 0;
  }
}

// vim:ts=8:sw=2:noet
