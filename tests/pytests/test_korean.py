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
