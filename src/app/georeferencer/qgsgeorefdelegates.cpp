/***************************************************************************
     qgsgeorefdelegates.cpp - SICNU port of QGIS georef delegates
     --------------------------------------
    Date                 : 14-Feb-2010 (upstream) / 2026-06-02 (SICNU port)
    Copyright            : (C) 2010 by Jack R, Maxim Dubinin (GIS-Lab)
    Email                : sim@gis-lab.info
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/
#include "qgsgeorefdelegates.h"

#include "qgsgeorefvalidators.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QRegularExpressionValidator>
#include <QString>

#include <cmath>
#include <limits>

// ------------------------- QgsDmsAndDdDelegate --------------------------- //
QgsDmsAndDdDelegate::QgsDmsAndDdDelegate( QWidget *parent )
  : QStyledItemDelegate( parent )
{}

QWidget *QgsDmsAndDdDelegate::createEditor( QWidget *parent, const QStyleOptionViewItem & /*option*/, const QModelIndex & /*index*/ ) const
{
  QLineEdit *editor = new QLineEdit( parent );
  QgsDMSAndDDValidator *validator = new QgsDMSAndDDValidator( editor );
  editor->setValidator( validator );

  return editor;
}

void QgsDmsAndDdDelegate::setEditorData( QWidget *editor, const QModelIndex &index ) const
{
  const QString value = index.model()->data( index, Qt::EditRole ).toString();

  QLineEdit *lineEdit = static_cast<QLineEdit *>( editor );
  lineEdit->setText( value );
}

void QgsDmsAndDdDelegate::setModelData( QWidget *editor, QAbstractItemModel *model, const QModelIndex &index ) const
{
  QLineEdit *lineEdit = static_cast<QLineEdit *>( editor );
  const QString stringValue = lineEdit->text();
  double value = 0;
  if ( stringValue.contains( ' ' ) )
  {
    const std::optional<double> parsed = dmsToDD( stringValue );
    if ( !parsed )
      return;
    value = *parsed;
  }
  else
  {
    bool ok = false;
    value = stringValue.toDouble( &ok );
    if ( !ok || !std::isfinite( value ) )
      return;
  }

  model->setData( index, value, Qt::EditRole );
}

void QgsDmsAndDdDelegate::updateEditorGeometry( QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex & /*index*/ ) const
{
  editor->setGeometry( option.rect );
}

std::optional<double> QgsDmsAndDdDelegate::dmsToDD( const QString &dms )
{
  const QString trimmed = dms.trimmed();
  if ( trimmed.isEmpty() )
    return std::nullopt;

  const QStringList list = trimmed.split( QRegularExpression( QStringLiteral( "\\s+" ) ), Qt::SkipEmptyParts );
  if ( list.isEmpty() || list.size() > 3 )
    return std::nullopt;

  auto parsePart = []( QString part, double &value ) {
    part.replace( ',', '.' );
    bool ok = false;
    value = part.toDouble( &ok );
    return ok && std::isfinite( value );
  };

  double degrees = 0.0;
  if ( !parsePart( list.at( 0 ), degrees ) )
    return std::nullopt;
  double res = std::fabs( degrees );

  double minutes = 0.0;
  if ( list.size() > 1 )
  {
    if ( !parsePart( list.at( 1 ), minutes ) || minutes < 0.0 || minutes >= 60.0 )
      return std::nullopt;
    res += minutes / 60.0;
  }

  double seconds = 0.0;
  if ( list.size() > 2 )
  {
    if ( !parsePart( list.at( 2 ), seconds ) || seconds < 0.0 || seconds >= 60.0 )
      return std::nullopt;
    res += seconds / 3600.0;
  }

  return trimmed.startsWith( '-' ) ? -res : res;
}

// ---------------------------- QgsCoordDelegate --------------------------- //
QgsCoordDelegate::QgsCoordDelegate( QWidget *parent )
  : QStyledItemDelegate( parent )
{}

QWidget *QgsCoordDelegate::createEditor( QWidget *parent, const QStyleOptionViewItem & /*option*/, const QModelIndex & /*index*/ ) const
{
  QLineEdit *editor = new QLineEdit( parent );
  const thread_local QRegularExpression re( QStringLiteral( "-?\\d*(\\.\\d+)?" ) );
  QRegularExpressionValidator *validator = new QRegularExpressionValidator( re, editor );
  editor->setValidator( validator );

  return editor;
}

void QgsCoordDelegate::setEditorData( QWidget *editor, const QModelIndex &index ) const
{
  const QString value = index.model()->data( index, Qt::EditRole ).toString();

  QLineEdit *lineEdit = static_cast<QLineEdit *>( editor );
  lineEdit->setText( value );
}

void QgsCoordDelegate::setModelData( QWidget *editor, QAbstractItemModel *model, const QModelIndex &index ) const
{
  QLineEdit *lineEdit = static_cast<QLineEdit *>( editor );
  const QString stringValue = lineEdit->text();
  const double value = stringValue.toDouble();
  model->setData( index, value, Qt::EditRole );
}

void QgsCoordDelegate::updateEditorGeometry( QWidget *editor, const QStyleOptionViewItem &option, const QModelIndex &index ) const
{
  Q_UNUSED( index )
  editor->setGeometry( option.rect );
}

// ---------------------------- RsGcpTypeDelegate -------------------------- //
RsGcpTypeDelegate::RsGcpTypeDelegate( QObject *parent )
  : QStyledItemDelegate( parent )
{}

QWidget *RsGcpTypeDelegate::createEditor( QWidget *parent, const QStyleOptionViewItem & /*option*/, const QModelIndex & /*index*/ ) const
{
  auto *cb = new QComboBox( parent );
  cb->setEditable( true );
  cb->addItems( mOptions );
  return cb;
}

void RsGcpTypeDelegate::setEditorData( QWidget *editor, const QModelIndex &index ) const
{
  auto *cb = qobject_cast<QComboBox *>( editor );
  if ( cb )
    cb->setCurrentText( index.data( Qt::EditRole ).toString() );
}

void RsGcpTypeDelegate::setModelData( QWidget *editor, QAbstractItemModel *model, const QModelIndex &index ) const
{
  auto *cb = qobject_cast<QComboBox *>( editor );
  if ( cb )
    model->setData( index, cb->currentText(), Qt::EditRole );
}
