# Copyright (c) 2006-Present, Redis Ltd.
# All rights reserved.
#
# Licensed under your choice of the Redis Source Available License 2.0
# (RSALv2); or (b) the Server Side Public License v1 (SSPLv1); or (c) the
# GNU Affero General Public License v3 (AGPLv3).


"""RLTest coverage for the integrated, deliberately limited Korean stemmer."""
from common import getConnectionByEnv, skip


@skip(cluster=True)
def testKoreanLanguage(env):
    """Verify Korean expansion, conservative preservation and RDB reload."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'ko', 'LANGUAGE', 'korean', 'STOPWORDS', 0,
               'SCHEMA', 'body', 'TEXT').ok()
    conn.execute_command('HSET', 'doc:1', 'body', '학생이 사과를 먹었다.')
    env.expect('FT.SEARCH', 'ko', '학생 사과 먹다', 'NOCONTENT',
               'DIALECT', 2).equal([1, 'doc:1'])
    env.expect('FT.SEARCH', 'ko', '학생이 사과를 먹었다', 'NOCONTENT',
               'LANGUAGE', 'KOREAN', 'DIALECT', 2).equal([1, 'doc:1'])
    env.expect('FT.SEARCH', 'ko', '학생 사과 먹다', 'VERBATIM',
               'NOCONTENT', 'DIALECT', 2).equal([0])
    env.expect('FT.SEARCH', 'ko', '먹다', 'RETURN', 1, 'body',
               'DIALECT', 2).equal([1, 'doc:1', ['body', '학생이 사과를 먹었다.']])
    env.expect('FT.SEARCH', 'ko', '먹다', 'LANGUAGE', 'ko').error()
    conn.execute_command('HSET', 'doc:2', 'body', '내가 길을 걸었다.')
    env.expect('FT.SEARCH', 'ko', '걷다', 'NOCONTENT', 'DIALECT', 2).equal([0])
    env.expect('FT.SEARCH', 'ko', '걸었다', 'NOCONTENT', 'DIALECT', 2).equal([1, 'doc:2'])
    for _ in env.reloadingIterator():
        env.expect('FT.SEARCH', 'ko', '학생 사과 먹다', 'NOCONTENT',
                   'DIALECT', 2).equal([1, 'doc:1'])


@skip(cluster=True)
def testKoreanNoStem(env):
    """Keep surface-only matching on NOSTEM fields."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'ko_ns', 'ON', 'HASH', 'PREFIX', 1, 'nostem:',
               'LANGUAGE', 'korean', 'STOPWORDS', 0,
               'SCHEMA', 'body', 'TEXT', 'NOSTEM').ok()
    conn.execute_command('HSET', 'nostem:1', 'body', '학생이 사과를 먹었다.')
    env.expect('FT.SEARCH', 'ko_ns', '먹다', 'NOCONTENT', 'DIALECT', 2).equal([0])
    env.expect('FT.SEARCH', 'ko_ns', '먹었다', 'VERBATIM',
               'NOCONTENT', 'DIALECT', 2).equal([1, 'nostem:1'])


@skip(cluster=True)
def testKoreanUpdateDeleteAndLanguageField(env):
    """Respect document language overrides and replace or remove old postings."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'ko_field', 'ON', 'HASH', 'PREFIX', 1, 'language:',
               'LANGUAGE', 'english', 'LANGUAGE_FIELD', 'lang', 'STOPWORDS', 0,
               'SCHEMA', 'body', 'TEXT').ok()
    conn.execute_command('HSET', 'language:1', 'body', '학생이 사과를 먹었다.', 'lang', 'korean')
    env.expect('FT.SEARCH', 'ko_field', '먹다', 'LANGUAGE', 'korean',
               'NOCONTENT', 'DIALECT', 2).equal([1, 'language:1'])
    conn.execute_command('HSET', 'language:1', 'body', '친구가 책을 읽었다.')
    env.expect('FT.SEARCH', 'ko_field', '먹다', 'LANGUAGE', 'korean',
               'NOCONTENT', 'DIALECT', 2).equal([0])
    env.expect('FT.SEARCH', 'ko_field', '친구 책 읽다', 'LANGUAGE', 'korean',
               'NOCONTENT', 'DIALECT', 2).equal([1, 'language:1'])
    conn.execute_command('DEL', 'language:1')
    env.expect('FT.SEARCH', 'ko_field', '읽다', 'LANGUAGE', 'korean',
               'NOCONTENT', 'DIALECT', 2).equal([0])


@skip(cluster=True)
def testKoreanHadaFamilies(env):
    """Both query paths should find surface and stem postings in both directions."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'families', 'PREFIX', 1, 'family:', 'LANGUAGE', 'korean',
               'STOPWORDS', 0, 'SCHEMA', 'body', 'TEXT').ok()
    families = [('공부', '를'), ('검색', '을'), ('개발', '을'), ('연구', '를'),
                ('사용', '을'), ('운동', '을'), ('사랑', '을')]
    for noun, particle in families:
        for suffix in ('', particle, '하다', '했다', '합니다', '하는'):
            word = noun + suffix
            conn.execute_command('HSET', 'family:' + word, 'body', word)
    for noun, particle in families:
        expected = sorted('family:' + noun + suffix for suffix in
                          ('', particle, '하다', '했다', '합니다', '하는'))
        subject = '가' if particle == '를' else '이'
        for suffix in ('', particle, subject, '하다', '했습니다', '한', '하였다'):
            query = '@body:' + noun + suffix
            result = env.cmd('FT.SEARCH', 'families', query, 'NOCONTENT', 'DIALECT', 2)
            env.assertEqual([result[0], *sorted(result[1:])], [6, *expected], message=query)
            env.expect('FT.AGGREGATE', 'families', query, 'GROUPBY', 0,
                       'REDUCE', 'COUNT', 0, 'AS', 'total', 'DIALECT', 2).equal([1, ['total', '6']])


@skip(cluster=True)
def testKoreanHadaScope(env):
    """Keep exact, field-limited, TAG and non-Korean queries isolated."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'scope', 'PREFIX', 1, 'scope:', 'LANGUAGE', 'korean',
               'STOPWORDS', 0, 'SCHEMA', 'body', 'TEXT', 'raw', 'TEXT', 'NOSTEM',
               'category', 'TAG').ok()
    conn.execute_command('HSET', 'scope:1', 'body', '한국어 공부했다', 'category', '공부하다')
    conn.execute_command('HSET', 'scope:2', 'raw', '공부하다')
    conn.execute_command('HSET', 'scope:3', 'body', '공부방 공부법 재공부했다 일하다 필요하다')
    conn.execute_command('HSET', 'scope:4', 'raw', '공부')
    conn.execute_command('HSET', 'scope:5', 'body', '공부 공부하고 공부를')
    for query in ('공부', '@body|raw:공부'):
        result = env.cmd('FT.SEARCH', 'scope', query, 'NOCONTENT', 'DIALECT', 2)
        env.assertEqual([result[0], *sorted(result[1:])], [3, 'scope:1', 'scope:4', 'scope:5'])
    for query in ('@raw:공부했다', '@category:{공부}', '일', '필요', '"한국어 공부"'):
        env.expect('FT.SEARCH', 'scope', query, 'NOCONTENT', 'DIALECT', 2).equal([0])
    for options in (('VERBATIM',), ('INFIELDS', 1, 'raw')):
        env.expect('FT.SEARCH', 'scope', '공부하다', *options, 'NOCONTENT',
                   'DIALECT', 2).equal([1, 'scope:2'])
    env.expect('FT.SEARCH', 'scope', '@body:공부', 'LANGUAGE', 'english',
               'NOCONTENT', 'DIALECT', 2).equal([1, 'scope:5'])
    env.expect('FT.SEARCH', 'scope', '@body:(한국어 $q)', 'PARAMS', 2, 'q', '공부',
               'RETURN', 1, 'body', 'DIALECT', 2).equal([1, 'scope:1', ['body', '한국어 공부했다']])
    env.expect('FT.AGGREGATE', 'scope', '공부', 'VERBATIM', 'GROUPBY', 0,
               'REDUCE', 'COUNT', 0, 'AS', 'total', 'DIALECT', 2).equal([1, ['total', '2']])
    for _ in env.reloadingIterator():
        env.expect('FT.AGGREGATE', 'scope', '@body:공부', 'GROUPBY', 0,
                   'REDUCE', 'COUNT', 0, 'AS', 'total', 'DIALECT', 2).equal([1, ['total', '2']])


@skip(cluster=True)
def testKoreanHadaNoFields(env):
    """Mixed NOFIELDS schemas must exclude literal lookalikes from derived matches."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'nf', 'PREFIX', 1, 'nf:', 'LANGUAGE', 'korean', 'NOFIELDS',
               'SCHEMA', 'body', 'TEXT', 'raw', 'TEXT', 'NOSTEM').ok()
    conn.execute_command('HSET', 'nf:1', 'raw', '공부하다')
    conn.execute_command('HSET', 'nf:2', 'body', '먹었다')
    env.expect('FT.SEARCH', 'nf', '먹다', 'NOCONTENT', 'DIALECT', 2).equal([1, 'nf:2'])
    conn.execute_command('HSET', 'nf:3', 'raw', r'\+검색하다 먹다')
    env.expect('FT.SEARCH', 'nf', '검색했다', 'NOCONTENT', 'DIALECT', 2).equal([0])
    env.expect('FT.SEARCH', 'nf', '먹어요', 'NOCONTENT', 'DIALECT', 2).equal([1, 'nf:2'])
    env.expect('FT.SEARCH', 'nf', '공부', 'NOCONTENT', 'DIALECT', 2).equal([0])
    env.expect('FT.SEARCH', 'nf', '공부하다', 'NOCONTENT', 'DIALECT', 2).equal([1, 'nf:1'])
    conn.execute_command('HSET', 'nf:4', 'body', '공부하다')
    env.expect('FT.SEARCH', 'nf', '공부', 'NOCONTENT', 'DIALECT', 2).equal([1, 'nf:4'])


@skip(cluster=True)
def testKoreanHadaWeight(env):
    """Equal-frequency bare forms should favor the user's side of the pair."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'weight', 'PREFIX', 1, 'w:', 'LANGUAGE', 'korean',
               'SCHEMA', 'body', 'TEXT').ok()
    conn.execute_command('HSET', 'w:1', 'body', '공부')
    conn.execute_command('HSET', 'w:2', 'body', '공부하다')
    env.expect('FT.SEARCH', 'weight', '공부', 'NOCONTENT', 'DIALECT', 2).equal([2, 'w:1', 'w:2'])
    env.expect('FT.SEARCH', 'weight', '공부하다', 'NOCONTENT', 'DIALECT', 2).equal([2, 'w:2', 'w:1'])

    conn.execute_command('HSET', 'w:3', 'body', '공부했다')
    conn.execute_command('HSET', 'w:4', 'body', '공부를')

    def scores(query):
        rows = env.cmd('FT.SEARCH', 'weight', query, 'NOCONTENT', 'WITHSCORES',
                       'SCORER', 'BM25STD', 'DIALECT', 2)
        env.assertEqual(rows[0], 4, message=rows)
        return dict(zip(rows[1::2], map(float, rows[2::2])))

    normal = scores('@body:공부')
    env.assertAlmostEqual(normal['w:2'], normal['w:1'] * 0.5, 1E-6)
    env.assertAlmostEqual(normal['w:3'], normal['w:4'] * 0.5, 1E-6)
    for weight in (0, 0.5, 2):
        weighted = scores('((@body:공부) => {$weight: %s;})' % weight)
        for key in normal:
            env.assertAlmostEqual(weighted[key], normal[key] * weight, 1E-6)


@skip(cluster=True)
def testKoreanHadaEndings(env):
    """Check the complete ending list and reject longer or partially matching tokens."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'endings', 'PREFIX', 1, 'e:', 'LANGUAGE', 'korean',
               'SCHEMA', 'body', 'TEXT').ok()
    endings = ('했다 했습니다 했어요 했고 했지만 했다고 했으면 한다 합니다 하고 하면 '
               '해서 해요 해도 하는 한 하였다 하였습니다').split()
    for ending in endings + ['했다니', '했', '했다면', '가방']:
        conn.execute_command('HSET', 'e:' + ending, 'body', '공부' + ending)
    for query in ('공부', '공부하다', '공부했어요'):
        rows = env.cmd('FT.SEARCH', 'endings', query, 'NOCONTENT', 'LIMIT', 0, 30, 'DIALECT', 2)
        env.assertEqual([rows[0], *sorted(rows[1:])],
                        [len(endings), *sorted('e:' + ending for ending in endings)])


def testKoreanHadaQueryOptions(env):
    """The coordinator should use the same query language and field scope as each shard."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'options', 'PREFIX', 1, 'opt:', 'LANGUAGE', 'korean',
               'SCHEMA', 'body', 'TEXT', 'title', 'TEXT').ok()
    conn.execute_command('HSET', 'opt:{one}', 'body', '공부하다')
    conn.execute_command('HSET', 'opt:{two}', 'body', '공부')
    conn.execute_command('HSET', 'opt:{three}', 'title', '공부했다')
    for args, count in [((), 3), (('LANGUAGE', 'english'), 1), (('INFIELDS', 1, 'body'), 2),
                        (('VERBATIM',), 1), (('EXPANDER', 'SYNONYM'), 1),
                        (('INKEYS', 1, 'opt:{one}'), 1),
                        (('LANGUAGE', 'korean', 'EXPANDER', 'SBSTEM'), 3)]:
        env.expect('FT.SEARCH', 'options', '공부', *args, 'LIMIT', 0, 0, 'DIALECT', 2).equal([count])
        env.expect('FT.AGGREGATE', 'options', '공부', *args, 'GROUPBY', 0, 'REDUCE',
                   'COUNT', 0, 'AS', 'total', 'DIALECT', 2).equal([1, ['total', str(count)]])

    conn.execute_command('HSET', 'opt:{one}', 'body', '한국어 공부하다')
    conn.execute_command('HSET', 'opt:{two}', 'body', '공부 한국어')
    conn.execute_command('HSET', 'opt:{three}', 'title', '한국어 문법을 공부했다')
    env.expect('FT.AGGREGATE', 'options', '한국어 공부', 'SLOP', 0, 'INORDER', 'GROUPBY', 0,
               'REDUCE', 'COUNT', 0, 'AS', 'total', 'DIALECT', 2).equal([1, ['total', '1']])
    env.expect('FT.AGGREGATE', 'options', '공부', 'LANGUAGE', 'ko',
               'DIALECT', 2).error().contains('No such language')
    env.expect('FT.CREATE', 'override', 'PREFIX', 1, 'override:', 'LANGUAGE', 'english',
               'SCHEMA', 'body', 'TEXT', 'raw', 'TEXT', 'NOSTEM').ok()
    conn.execute_command('HSET', 'override:{one}', 'body', '공부하다')
    env.expect('FT.CREATE', 'stops', 'PREFIX', 1, 'stops:', 'LANGUAGE', 'korean',
               'STOPWORDS', 1, '공부', 'SCHEMA', 'body', 'TEXT').ok()
    conn.execute_command('HSET', 'stops:{one}', 'body', '공부하다')
    env.expect('FT.AGGREGATE', 'stops', '공부', 'NOSTOPWORDS', 'GROUPBY', 0,
               'REDUCE', 'COUNT', 0, 'AS', 'total', 'DIALECT', 2).equal([1, ['total', '1']])
    env.expect('FT.AGGREGATE', 'override', '공부', 'LANGUAGE', 'korean', 'GROUPBY', 0,
               'REDUCE', 'COUNT', 0, 'AS', 'total', 'DIALECT', 2).equal([1, ['total', '1']])


@skip(cluster=True)
def testKoreanHadaOffsets(env):
    """An identical verb in a NOSTEM field must not supply positions for the derived term."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'positions', 'PREFIX', 1, 'pos:', 'LANGUAGE', 'korean',
               'SCHEMA', 'body', 'TEXT', 'raw', 'TEXT', 'NOSTEM').ok()
    raw = '한국어 공부하다 셋 넷'
    conn.execute_command('HSET', 'pos:1', 'body', '공부하다 하나 둘', 'raw', raw)
    conn.execute_command('HSET', 'pos:2', 'body', '한국어 공부하다')
    env.expect('FT.SEARCH', 'positions', '한국어 공부', 'SLOP', 0, 'INORDER', 'NOCONTENT',
               'DIALECT', 2).equal([1, 'pos:2'])
    env.expect('FT.SEARCH', 'positions', '공부', 'INKEYS', 1, 'pos:1', 'RETURN', 1, 'raw',
               'HIGHLIGHT', 'FIELDS', 1, 'raw', 'DIALECT', 2).equal([1, 'pos:1', ['raw', raw]])


@skip(cluster=True)
def testKoreanHadaMixedPostings(env):
    """Bare mirrors retain field weight and remain hidden from term enumeration."""
    conn = getConnectionByEnv(env)
    env.expect('FT.CREATE', 'mixed', 'PREFIX', 1, 'm:', 'LANGUAGE', 'korean',
               'SCHEMA', 'body', 'TEXT', 'WEIGHT', 5, 'raw', 'TEXT', 'NOSTEM').ok()
    conn.execute_command('HSET', 'm:1', 'body', '공부')
    conn.execute_command('HSET', 'm:2', 'body', '공부하다')
    env.expect('FT.SEARCH', 'mixed', '공부', 'NOCONTENT', 'WITHSCORES', 'SCORER', 'DISMAX',
               'DIALECT', 2).equal([2, 'm:1', '5', 'm:2', '2.5'])
    env.expect('FT.SEARCH', 'mixed', "w'??공부'", 'VERBATIM', 'NOCONTENT',
               'DIALECT', 2).equal([0])
    terms = env.cmd('FT.SPELLCHECK', 'mixed', '가나공부', 'DISTANCE', 2)
    env.assertEqual([word for score, word in terms[0][2]], ['공부'])
