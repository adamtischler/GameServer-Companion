#pragma once

#include "backend/nvcomputer.h"

#include <QObject>
#include <QVector>

// The computer list CompanionLibrary reads, without discovery or polling.
class ComputerManager : public QObject
{
    Q_OBJECT
public:
    QVector<NvComputer*> computers;
    QVector<NvComputer*> getComputers() { return computers; }
signals:
    void computerStateChanged(NvComputer* computer);
};
