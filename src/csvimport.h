#pragma once

#include "project.h"

#include <QByteArray>
#include <QString>

bool importCsvIntoProject(const QByteArray &csv, Project *project, QString *error = nullptr);