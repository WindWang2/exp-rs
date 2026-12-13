// rs_hierarchy_class_consolidator.cpp — OBIA Multi-scale class consistency consolidation.
#include "rs_hierarchy_class_consolidator.h"
#include "rs_majority_vote.h"

#include <QHash>

QMap<int, QMap<quint32, int>> RsHierarchyClassConsolidator::consolidate(
  const RsObjectHierarchy &hierarchy,
  const QMap<int, QMap<quint32, int>> &levelSegmentClasses,
  RsConsolidationMode mode )
{
  QMap<int, QMap<quint32, int>> result = levelSegmentClasses;

  const int numLevels = hierarchy.levelCount();
  if ( numLevels <= 1 || result.isEmpty() )
    return result;

  if ( mode == RsConsolidationMode::BottomUpMajorityVote )
  {
    for ( int lvl = 0; lvl < numLevels - 1; ++lvl )
    {
      const int coarseLvl = lvl + 1;
      const auto &coarseMap = hierarchy.level( coarseLvl );
      const auto coarseSegIds = coarseMap.uniqueLabels();

      for ( quint32 coarseId : coarseSegIds )
      {
        const QVector<quint32> children = hierarchy.childrenOf( coarseLvl, coarseId );
        if ( children.isEmpty() )
          continue;

        QHash<int, int> classVotes;
        for ( quint32 childId : children )
        {
          if ( result[lvl].contains( childId ) )
          {
            int cId = result[lvl][childId];
            classVotes[cId]++;
          }
        }

        // ADR 0060: the tie-break kernel has a single implementation.
        // majorityKeyWithTieBreak applies the same rule the local kernel
        // did (most votes, ties → smaller id); the empty-votes case is
        // guarded explicitly because the shared kernel yields 0 there.
        if ( !classVotes.isEmpty() )
        {
          result[coarseLvl][coarseId] = majorityKeyWithTieBreak( classVotes );
        }
      }
    }
  }
  else if ( mode == RsConsolidationMode::TopDownInheritance )
  {
    for ( int coarseLvl = numLevels - 1; coarseLvl >= 1; --coarseLvl )
    {
      const int fineLvl = coarseLvl - 1;
      const auto &coarseMap = hierarchy.level( coarseLvl );
      const auto coarseSegIds = coarseMap.uniqueLabels();

      for ( quint32 coarseId : coarseSegIds )
      {
        if ( !result[coarseLvl].contains( coarseId ) )
          continue;

        int parentClass = result[coarseLvl][coarseId];
        const QVector<quint32> children = hierarchy.childrenOf( coarseLvl, coarseId );

        for ( quint32 childId : children )
        {
          result[fineLvl][childId] = parentClass;
        }
      }
    }
  }
  else if ( mode == RsConsolidationMode::ProbabilityWeightedVote )
  {
    for ( int lvl = 0; lvl < numLevels - 1; ++lvl )
    {
      const int coarseLvl = lvl + 1;
      const auto &coarseMap = hierarchy.level( coarseLvl );
      const auto &fineMap = hierarchy.level( lvl );
      const auto coarseSegIds = coarseMap.uniqueLabels();

      for ( quint32 coarseId : coarseSegIds )
      {
        const QVector<quint32> children = hierarchy.childrenOf( coarseLvl, coarseId );
        if ( children.isEmpty() )
          continue;

        // Pixel-count weights are integral (RsSegmentMap::pixelCount is int),
        // so the shared kernel applies unchanged: the double accumulation
        // only ever held integer-valued doubles, and a parent object's total
        // pixel count already lives inside the system's int invariant.
        QHash<int, int> classWeights;
        for ( quint32 childId : children )
        {
          if ( result[lvl].contains( childId ) )
          {
            int cId = result[lvl][childId];
            classWeights[cId] += fineMap.pixelCount( childId );
          }
        }

        if ( !classWeights.isEmpty() )
        {
          result[coarseLvl][coarseId] = majorityKeyWithTieBreak( classWeights );
        }
      }
    }
  }

  return result;
}
